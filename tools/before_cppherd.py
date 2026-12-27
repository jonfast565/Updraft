# Runs once, before the first `cppherd fix` of this repository, and goes with the commit of the rewrite:
#   cppherd format . && python3 tools/before_cppherd.py . && cppherd fix . && python3 tools/after_cppherd.py . && cppherd check .
# CMake lists that build file names from a variable: written out, so that the tool (and a reader) finds each file.
import re,sys
root=sys.argv[1]
def edit(p,f):
    s=open(f'{root}/{p}').read(); n=f(s); assert n!=s,p; open(f'{root}/{p}','w').write(n)
def classes(lib):
    def f(s):
        m=re.search(r'set\(_classes ([^)]*)\)\n',s); names=m.group(1).split()
        s=s.replace(m.group(0),'')
        loop=re.search(r'foreach\(class IN LISTS _classes\)\n.*?endforeach\(\)\n',s,re.S)
        files='\n'.join(f'  include/updraft/{lib}/{n}.h src/{n}.cpp' for n in names)
        return s.replace(loop.group(0),f'list(APPEND _sources\n{files})\n')
    return f
edit('libs/setup_ui/CMakeLists.txt',classes('setup_ui')); edit('libs/ide_ui/CMakeLists.txt',classes('ide_ui'))
def tests(s):
    line='  updraft_add_test(${suite} SOURCES fleet_server/${suite}.cpp fleet_server/StoreFixture.h LIBS updraft_fleetserver updraft_testsupport)\n'
    head=re.search(r'foreach\(suite IN ITEMS (tst_retention[^)]*)\)\n',s); assert line in s
    out=''.join(line[2:].replace('${suite}',n) for n in head.group(1).split())
    return s.replace(line,'').replace(head.group(0),out+head.group(0))
edit('tests/CMakeLists.txt',tests)
def qt(s):
    line='    updraft_add_qt_test(${suite} SOURCES gui/packager/${suite}.cpp LIBS Updraft::packager_ui updraft_testsupport Qt6::Widgets Qt6::Quick)\n'
    head=re.search(r'  foreach\(suite (tst_packager_desk tst_packager_ui)\)[^\n]*\n',s); assert line in s
    out=''.join(line[2:].replace('${suite}',n) for n in head.group(1).split())
    return s.replace(line,'').replace(head.group(0),out+head.group(0))
edit('tests/QtSuites.cmake',qt)
# tests/support is on the include path; a Time.h of its own there would hide <time.h>. So its files are named with their folder.
import os
support=set(os.listdir(f'{root}/tests/support'))
for d,_,fs in os.walk(f'{root}/tests'):
    for f in fs:
        if not f.endswith(('.h','.cpp','.mm')): continue
        p=f'{d}/{f}'; here=d.endswith('tests/support'); s=open(p).read()
        def sub(m):
            name=m.group(1); base=name.split('/')[-1]
            if here or base not in support: return m.group(0)
            if '/' not in name and os.path.exists(f'{d}/{name}'): return m.group(0)
            if '/' in name and os.path.normpath(f'{d}/{name}')!=os.path.normpath(f'{root}/tests/support/{base}'): return m.group(0)
            return f'#include "support/{base}"'
        n=re.sub(r'#include "([^"]+)"',sub,s)
        if n!=s: open(p,'w').write(n)
edit('tests/CMakeLists.txt',lambda s:s.replace('target_include_directories(updraft_doctest PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)','target_include_directories(updraft_doctest PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})'))

# doctest is implemented once, so not in a file whose types go to files of their own. What keeps the suites off the real
# credential store goes along: that file is a part of every suite.
p=f'{root}/tests/support/Runner.cpp'; s=open(p).read()
if 'DOCTEST_CONFIG_IMPLEMENT' in s:
    b=s.index('// No suite, and no program a suite starts'); b=s.rindex('namespace\n{',0,b); e=s.index('} // namespace\n',b)+len('} // namespace\n')
    guard=s[b:e]; s=s[:b]+s[e:].lstrip('\n'); s=s.replace('#define DOCTEST_CONFIG_IMPLEMENT\n','')
    open(p,'w').write(s)
    open(f'{root}/tests/support/Doctest.cpp','w').write("// doctest itself. Every suite needs this file, and so gets what is in it.\n#define DOCTEST_CONFIG_IMPLEMENT\n#include <doctest/doctest.h>\n\n#include <cstdlib>\n\n"+guard)
edit('tests/CMakeLists.txt',lambda s:s if 'support/Doctest.cpp' in s else s.replace('STATIC support/Runner.cpp','STATIC support/Doctest.cpp support/Runner.cpp'))

# Main is the class, with a file of its own; the program's main() stands beside QtMain.cpp and GuiMain.cpp.
if os.path.exists(f'{root}/tests/support/Main.cpp'): os.rename(f'{root}/tests/support/Main.cpp',f'{root}/tests/support/StdMain.cpp')
edit('tests/CMakeLists.txt',lambda s:s.replace('support/Main.cpp','support/StdMain.cpp'))

# The programs beside the suites name the helpers of tests/support like the suites do.
edit('tests/CMakeLists.txt',lambda s:s if 'updraft-deskbench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})' in s else re.sub(r'(add_executable\(updraft-deskbench[^)]*\)\n)',r'\1target_include_directories(updraft-deskbench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})\n',s))

# By hand: helpers that nothing uses, and a name that two namespaces have.
def without(name,begin):
    def f(s):
        if begin not in s: return s+' '
        b=s.index(begin); e=s.index('\n}\n',b)+3
        while s[b-2:b]!='\n\n' and s[s.rindex('\n',0,b-1)+1:].startswith('//'): b=s.rindex('\n',0,b-1)+1
        return s[:b]+s[e:].lstrip('\n')
    return f
def once(p,has,f):
    if has in open(f'{root}/{p}').read(): edit(p,f)
once('apps/updraftctl/Publish.cpp','std::string fileName(',without('fileName','std::string fileName('))
def xml(s):
    b=s.index('namespace\n{\n\nbool same('); e=s.index('} // namespace\n',b)+len('} // namespace\n'); return s[:b]+s[e:].lstrip('\n')
once('tests/base/tst_base_xml.cpp','bool same(',xml)
rig=[f for f in os.listdir(f'{root}/tests/desk') if f.endswith('.h') and ' = Scope::Control' in open(f'{root}/tests/desk/{f}').read()]
for f in rig: edit(f'tests/desk/{f}',lambda s:s.replace(' = Scope::Control',' = desk::Scope::Control'))
def trusted(s):
    b=s.index('namespace\n{\n\nbool systemSid('); e=s.index('} // namespace\n',b)+len('} // namespace\n'); return s[:b]+s[e:].lstrip('\n')
once('libs/base/src/TrustedPath.cpp','bool othersMay(',trusted)

# Which test network a suite gets is said by the build, not by the order of its includes.
edit('tests/agent/AgentFixture.h',lambda s:re.sub(r'#ifndef UPDRAFT_GUI_TEST_NETWORK[^\n]*\n#include "support/TestNetwork.h"\n#endif\n','#ifdef UPDRAFT_GUI_TEST_NETWORK\n#include "../gui/support/GuiTestNetwork.h"\n#else\n#include "support/TestNetwork.h"\n#endif\n',s))
edit('tests/gui/support/GuiTestNetwork.h',lambda s:s.replace('#define UPDRAFT_GUI_TEST_NETWORK\n',''))
edit('tests/support/TestNetwork.h',lambda s:re.sub(r'A GUI suite includes tests/gui/support/GuiTestNetwork.h\s*(//\s*)?first instead, on the Qt loop\.','A Qt suite gets the one of\n// tests/gui/support/GuiTestNetwork.h instead.',s))
edit('tests/CMakeLists.txt',lambda s:s.replace('  target_compile_definitions(${name} PRIVATE UPDRAFT_QT_TEST)\n  updraft_qt_printers','  target_compile_definitions(${name} PRIVATE UPDRAFT_QT_TEST UPDRAFT_GUI_TEST_NETWORK)\n  updraft_qt_printers'))

# Snap, the class, and snap, the program, would be one file on a disk that takes A for a.
if os.path.exists(f'{root}/apps/updraft-macosx/test/snap.mm'): os.rename(f'{root}/apps/updraft-macosx/test/snap.mm',f'{root}/apps/updraft-macosx/test/SnapMain.mm')
edit('apps/updraft-macosx/CMakeLists.txt',lambda s:s.replace('test/snap.mm','test/SnapMain.mm'))

# Two short notes that end up above their class: a first sentence that says what it is for.
def note(old,new):
    for d,_,fs in os.walk(f'{root}/libs/agent'):
        for f in fs:
            p=f'{d}/{f}'; s=open(p).read()
            if old in s: open(p,'w').write(s.replace(old,new,1)); return
    raise SystemExit(old)
note('// HKEY_LOCAL_MACHINE, the 64-bit view','// Windows: reads numbers and short texts from HKEY_LOCAL_MACHINE in the 64-bit registry view.')
note('// Haiku has one user, and','// The account system of computers where local accounts are not managed: everything is answered with unsupported. Haiku has one user, and')
