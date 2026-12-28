#include "LateCurl.h"

#include <cstdarg>
#include <dlfcn.h>

// Its header wraps these in macros that check the types.
#undef curl_easy_setopt
#undef curl_easy_getinfo
#undef curl_multi_setopt

void* LateCurl::symbol(const char* name)
{
    static void* const library = ::dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);

    return library ? ::dlsym(library, name) : nullptr;
}

// What a caller gives after the named arguments is one pointer, long or curl_off_t, each as wide as a pointer here.
static_assert(sizeof(void*) == sizeof(long) && sizeof(void*) == sizeof(curl_off_t));

#define UPDRAFT_REAL(name) LateCurl::find(#name, &name)

extern "C"
{
    CURLcode curl_global_init(long flags)
    {
        const auto real = UPDRAFT_REAL(curl_global_init);

        return real ? real(flags) : CURLE_FAILED_INIT;
    }

    curl_version_info_data* curl_version_info(CURLversion version)
    {
        static curl_version_info_data none = {};
        const auto real = UPDRAFT_REAL(curl_version_info);

        return real ? real(version) : &none;
    }

    CURL* curl_easy_init()
    {
        const auto real = UPDRAFT_REAL(curl_easy_init);

        return real ? real() : nullptr;
    }

    CURLcode curl_easy_setopt(CURL* easy, CURLoption option, ...)
    {
        va_list more;

        va_start(more, option);

        void* const value = va_arg(more, void*);

        va_end(more);

        const auto real = UPDRAFT_REAL(curl_easy_setopt);

        return real ? real(easy, option, value) : CURLE_FAILED_INIT;
    }

    CURLcode curl_easy_getinfo(CURL* easy, CURLINFO info, ...)
    {
        va_list more;

        va_start(more, info);

        void* const value = va_arg(more, void*);

        va_end(more);

        const auto real = UPDRAFT_REAL(curl_easy_getinfo);

        return real ? real(easy, info, value) : CURLE_FAILED_INIT;
    }

    CURLcode curl_easy_pause(CURL* easy, int bitmask)
    {
        const auto real = UPDRAFT_REAL(curl_easy_pause);

        return real ? real(easy, bitmask) : CURLE_FAILED_INIT;
    }

    const char* curl_easy_strerror(CURLcode code)
    {
        const auto real = UPDRAFT_REAL(curl_easy_strerror);

        return real ? real(code) : "This computer has no libcurl (libcurl.so.4), which connections need";
    }

    void curl_easy_cleanup(CURL* easy)
    {
        if (const auto real = UPDRAFT_REAL(curl_easy_cleanup))
        {
            real(easy);
        }
    }

    CURLM* curl_multi_init()
    {
        const auto real = UPDRAFT_REAL(curl_multi_init);

        return real ? real() : nullptr;
    }

    CURLMcode curl_multi_setopt(CURLM* multi, CURLMoption option, ...)
    {
        va_list more;

        va_start(more, option);

        void* const value = va_arg(more, void*);

        va_end(more);

        const auto real = UPDRAFT_REAL(curl_multi_setopt);

        return real ? real(multi, option, value) : CURLM_INTERNAL_ERROR;
    }

    CURLMcode curl_multi_add_handle(CURLM* multi, CURL* easy)
    {
        const auto real = UPDRAFT_REAL(curl_multi_add_handle);

        return real ? real(multi, easy) : CURLM_INTERNAL_ERROR;
    }

    CURLMcode curl_multi_remove_handle(CURLM* multi, CURL* easy)
    {
        const auto real = UPDRAFT_REAL(curl_multi_remove_handle);

        return real ? real(multi, easy) : CURLM_INTERNAL_ERROR;
    }

    CURLMcode curl_multi_socket_action(CURLM* multi, curl_socket_t socket, int events, int* running)
    {
        const auto real = UPDRAFT_REAL(curl_multi_socket_action);

        return real ? real(multi, socket, events, running) : CURLM_INTERNAL_ERROR;
    }

    CURLMsg* curl_multi_info_read(CURLM* multi, int* left)
    {
        const auto real = UPDRAFT_REAL(curl_multi_info_read);

        return real ? real(multi, left) : nullptr;
    }

    CURLMcode curl_multi_cleanup(CURLM* multi)
    {
        const auto real = UPDRAFT_REAL(curl_multi_cleanup);

        return real ? real(multi) : CURLM_INTERNAL_ERROR;
    }

    curl_slist* curl_slist_append(curl_slist* list, const char* text)
    {
        const auto real = UPDRAFT_REAL(curl_slist_append);

        return real ? real(list, text) : nullptr;
    }

    void curl_slist_free_all(curl_slist* list)
    {
        if (const auto real = UPDRAFT_REAL(curl_slist_free_all))
        {
            real(list);
        }
    }

} // extern "C"
