#include "NtSystem.h"

#include <accctrl.h>
#include <cstdio>
#include <memory>

namespace updraft::win9x {

namespace {

// A function of a system DLL that is loaded already; null where Windows does not have it.
template <typename F> F *find(const char *dll, const char *name)
{
    const HMODULE module = LoadLibraryA(dll);   // stays loaded
    return module ? reinterpret_cast<F *>(reinterpret_cast<void *>(GetProcAddress(module, name))) : nullptr;
}

using CreateSid = BOOL WINAPI(PSID_IDENTIFIER_AUTHORITY, BYTE, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, PSID *);
using IsMember = BOOL WINAPI(HANDLE, PSID, BOOL *);
using SidText = BOOL WINAPI(PSID, char **);
using OpenToken = BOOL WINAPI(HANDLE, DWORD, HANDLE *);
using TokenInfo = BOOL WINAPI(HANDLE, TOKEN_INFORMATION_CLASS, void *, DWORD, DWORD *);
using Security = DWORD WINAPI(char *, SE_OBJECT_TYPE, SECURITY_INFORMATION, PSID *, PSID *, PACL *, PACL *, PSECURITY_DESCRIPTOR *);
using CreateFileAt = HANDLE WINAPI(const char *, DWORD, DWORD, SECURITY_ATTRIBUTES *, DWORD, DWORD, HANDLE);
using Describe = BOOL WINAPI(const char *, DWORD, PSECURITY_DESCRIPTOR *, ULONG *);
using GetAceAt = BOOL WINAPI(PACL, DWORD, void **);
using MakeJob = HANDLE WINAPI(SECURITY_ATTRIBUTES *, const char *);
using AssignJob = BOOL WINAPI(HANDLE, HANDLE);
using EndJob = BOOL WINAPI(HANDLE, UINT);

constexpr const char *kAdvapi = "advapi32.dll", *kKernel = "kernel32.dll";

struct LocalFreer {
    void *p = nullptr;
    ~LocalFreer() { if (p) LocalFree(p); }
};

std::string textOf(PSID sid)
{
    LocalFreer text;
    const auto convert = find<SidText>(kAdvapi, "ConvertSidToStringSidA");
    return convert && convert(sid, reinterpret_cast<char **>(&text.p)) ? std::string(static_cast<char *>(text.p)) : std::string();
}

std::string thisUser()
{
    const auto open = find<OpenToken>(kAdvapi, "OpenProcessToken");
    const auto info = find<TokenInfo>(kAdvapi, "GetTokenInformation");
    HANDLE token = nullptr;
    if (!open || !info || !open(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    info(token, TokenUser, nullptr, 0, &size);
    const auto user = std::make_unique<char[]>(size + 1);
    const bool read = info(token, TokenUser, user.get(), size, &size);
    CloseHandle(token);
    return read ? textOf(reinterpret_cast<TOKEN_USER *>(user.get())->User.Sid) : std::string();
}

} // namespace

int NtSystem::version()
{
#if UPDRAFT_NT_FEATURES
    const DWORD v = GetVersion();
    return v & 0x80000000 ? 0 : int(v & 0xff);
#else
    return 0;
#endif
}

std::string NtSystem::systemFile(const char *name)
{
    char folder[MAX_PATH];
    const std::string path = std::string(folder, GetSystemDirectoryA(folder, sizeof folder)) + "\\" + name;
    return GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES ? std::string() : path;
}

const char *NtSystem::lockName() { return version() >= 5 ? "Global\\UpdraftClient" : "UpdraftClient"; }

bool NtSystem::administrator()
{
    const auto make = find<CreateSid>(kAdvapi, "AllocateAndInitializeSid");
    const auto member = find<IsMember>(kAdvapi, "CheckTokenMembership");
    SID_IDENTIFIER_AUTHORITY nt = {SECURITY_NT_AUTHORITY};
    PSID administrators = nullptr;   // a small leak, once
    BOOL yes = TRUE;                 // when in doubt: then the folder is looked at
    if (make && member && make(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &administrators)) member(nullptr, administrators, &yes);
    return yes;
}

// SYSTEM, Administrators, Windows' own installer, this person, and Power Users: 2000 and XP let those write to Program Files, and
// they can become administrators anyway.
bool NtSystem::trusted(void *sid)
{
    static const std::string me = thisUser();
    const std::string who = textOf(sid);
    for (const char *known : {"S-1-5-18", "S-1-5-32-544", "S-1-5-32-547", "S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464"})
        if (who == known) return true;
    return !who.empty() && who == me;
}

// "P": nothing from the folder is added, so only administrators, SYSTEM and whoever runs this get in.
HANDLE NtSystem::createPrivate(const std::string &path)
{
    const auto describe = version() >= 5 ? find<Describe>(kAdvapi, "ConvertStringSecurityDescriptorToSecurityDescriptorA") : nullptr;
    const auto create = find<CreateFileAt>(kKernel, "CreateFileA");
    const std::string me = describe ? thisUser() : std::string();
    const std::string rights = "D:P(A;;FA;;;BA)(A;;FA;;;SY)(A;;FA;;;" + me + ")";
    LocalFreer free;
    SECURITY_ATTRIBUTES who = {sizeof who, nullptr, FALSE};
    if (!describe || !create || me.empty() || !describe(rights.c_str(), 1, &who.lpSecurityDescriptor, nullptr)) return INVALID_HANDLE_VALUE;
    free.p = who.lpSecurityDescriptor;
    std::remove(path.c_str());   // one that is there would keep its own permissions
    return create(path.c_str(), GENERIC_WRITE, 0, &who, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
}

std::string NtSystem::distrust(const std::string &path)
{
    if (version() < 5 || !administrator()) return {};
    DWORD disk = 0;
    if (GetVolumeInformationA(path.substr(0, 3).c_str(), nullptr, 0, nullptr, nullptr, &disk, nullptr, 0) && !(disk & FS_PERSISTENT_ACLS)) return {};
    const auto security = find<Security>(kAdvapi, "GetNamedSecurityInfoA");
    const auto aceAt = find<GetAceAt>(kAdvapi, "GetAce");
    const std::string others = "Others can change " + path + ": only administrators may";
    PSID owner = nullptr;
    PACL list = nullptr;
    LocalFreer all;
    std::string name = path;
    const DWORD attributes = GetFileAttributesA(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return path + " is not an ordinary file or folder";
    if (!security || !aceAt || security(name.data(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &list, nullptr, &all.p) != ERROR_SUCCESS)
        return "Cannot read who may change " + path;
    if (!owner || !list || !trusted(owner)) return others;
    constexpr DWORD kChange = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;
    for (DWORD i = 0; i < list->AceCount; ++i) {
        ACE_HEADER *ace = nullptr;
        if (!aceAt(list, i, reinterpret_cast<void **>(&ace))) return others;
        if ((ace->AceFlags & INHERIT_ONLY_ACE) || ace->AceType == ACCESS_DENIED_ACE_TYPE) continue;
        auto *allowed = reinterpret_cast<ACCESS_ALLOWED_ACE *>(ace);
        if (ace->AceType != ACCESS_ALLOWED_ACE_TYPE) return others;   // a kind this program does not know
        if ((allowed->Mask & kChange) && !trusted(&allowed->SidStart)) return others;
    }
    return {};
}

NtJob::NtJob()
{
    const auto make = NtSystem::version() >= 5 ? find<MakeJob>(kKernel, "CreateJobObjectA") : nullptr;
    if (make) m_job = make(nullptr, nullptr);
}

NtJob::~NtJob()
{
    if (m_job) CloseHandle(m_job);   // what an installer leaves running goes on
}

bool NtJob::add(HANDLE process) const
{
    const auto assign = find<AssignJob>(kKernel, "AssignProcessToJobObject");
    return m_job && assign && assign(m_job, process);
}

void NtJob::end() const
{
    if (const auto stop = find<EndJob>(kKernel, "TerminateJobObject")) stop(m_job, 1);
}

} // namespace updraft::win9x
