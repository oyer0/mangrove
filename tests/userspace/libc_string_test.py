#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Production byte-string APIs, exact reference checks and historical ASan control."""
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[2]
CC=sys.argv[1] if len(sys.argv)>1 else 'gcc'
CODE=r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern char *probe_strncat(char *,const char *,size_t);
extern char *probe_strrchr(const char *,int);
extern char *probe_strstr(const char *,const char *);
extern char *probe_strpbrk(const char *,const char *);
extern size_t probe_strspn(const char *,const char *);
extern size_t probe_strcspn(const char *,const char *);
extern int probe_strcoll(const char *,const char *);
extern size_t probe_strxfrm(char *,const char *,size_t);
extern void *probe_memchr(const void *,int,size_t);
extern char *probe_strtok(char *,const char *);
extern char *probe_strcat(char *,const char *);
int main(void){
    char sample[] = { 'a', (char)0x80, 'b', 'a', 0 };
    assert(probe_strrchr(sample, 'a') == sample + 3);
    assert(probe_strrchr(sample, 0) == sample + 4);
    assert(probe_strrchr(sample, 'z') == NULL);
    const char haystack[] = "one two one";
    assert(probe_strstr(haystack, "two") == haystack + 4);
    assert(probe_strstr(haystack, "") == haystack);
    assert(probe_strstr("abc", "abcd") == NULL);
    assert(probe_memchr(sample, 0x180, sizeof sample) == sample + 1);
    assert(probe_memchr(sample, 'z', sizeof sample) == NULL);
    assert(probe_strspn("aaabxyz", "ab") == 4);
    assert(probe_strcspn("abcxyz", "xz") == 3);
    const char candidates[] = "abcdef";
    assert(probe_strpbrk(candidates, "xzde") == candidates + 3);
    assert(probe_strcoll("alpha", "beta") < 0);
    char transformed[5];
    assert(probe_strxfrm(transformed, "alphabet", sizeof transformed) == 8);
    assert(!strcmp(transformed, "alph"));
    assert(probe_strxfrm(NULL, "alphabet", 0) == 8);
    char combined[16] = "north";
    assert(probe_strcat(combined, "wind") == combined);
    assert(!strcmp(combined, "northwind"));
    char tokens[] = ",,red,,green,blue,,";
    assert(!strcmp(probe_strtok(tokens, ","), "red"));
    assert(!strcmp(probe_strtok(NULL, ","), "green"));
    assert(!strcmp(probe_strtok(NULL, ","), "blue"));
    assert(probe_strtok(NULL, ",") == NULL);
    assert(!strcmp(probe_strtok(tokens, ""), tokens));
    assert(probe_strtok(NULL, "") == NULL);
    unsigned cases=0;
    for(unsigned prefix=0;prefix<=8;prefix++)
    for(unsigned length=1;length<=24;length++)
    for(unsigned count=0;count<=length;count++)
    for(unsigned zero=0;zero<=length;zero++){
        char *source=malloc(length);assert(source);
        for(unsigned i=0;i<length;i++)source[i]=(char)(0x80U+i);
        if(zero<length)source[zero]=0;
        char actual[64],expected[64];memset(actual,0xa5,sizeof actual);
        for(unsigned i=0;i<prefix;i++)actual[i]='A';actual[prefix]=0;
        memcpy(expected,actual,sizeof expected);
        unsigned copied=0;
        while(copied<count && copied<length && source[copied]){
            expected[prefix+copied]=source[copied];copied++;
        }
        expected[prefix+copied]=0;
        assert(probe_strncat(actual,source,count)==actual);
        assert(!memcmp(actual,expected,sizeof actual));free(source);cases++;
    }
    printf("Production string APIs plus %u bounded strncat cases: PASS\n",cases);
}
'''
with tempfile.TemporaryDirectory(prefix='mangrove-libc-string-') as name:
    folder=Path(name);fixture=folder/'test.c';fixture.write_text(CODE)
    old=folder/'historical.c'
    old.write_bytes(subprocess.check_output(['git','show','e28b0b2f107dc759948672820fac285d7ad5587e:libc/src/string.c'],cwd=ROOT))
    legacy_include=folder/'legacy-include';legacy_include.mkdir()
    (legacy_include/'string.h').write_text(r'''#pragma once
#include <stdint.h>
typedef unsigned long long usize;
typedef unsigned char u8;
usize strlen(const char *);
int strcmp(const char *,const char *);
int strncmp(const char *,const char *,usize);
char *strchr(const char *,int);
char *strcpy(char *,const char *);
char *strncpy(char *,const char *,usize);
char *strncat(char *,const char *,usize);
void *memset(void *,int,usize);
void *memcpy(void *,const void *,usize);
void *memmove(void *,const void *,usize);
int memcmp(const void *,const void *,usize);
''')
    base_flags=[CC,'-std=c17','-O1','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',
                '-fno-builtin']
    sanitizer_flags=shlex.split(os.environ.get(
        'MANGROVE_SANITIZER_FLAGS',
        '-fsanitize=address,undefined -fno-sanitize-recover=all'))
    asan_control_flags=['-fsanitize=address,undefined','-fno-sanitize-recover=all']
    renames=['strlen','strcmp','strncmp','strchr','strrchr','strstr','strpbrk',
             'strspn','strcspn','strcpy','strncpy','strncat','strcoll','strxfrm',
             'strcat','memchr','memset','memcpy','memmove','memcmp']
    for historical,source in [(False,ROOT/'libc/src/string.c'),(True,old)]:
        flags=base_flags+(asan_control_flags if historical else sanitizer_flags)
        obj=folder/'string.o';binary=folder/'test'
        includes=['-I'+str(legacy_include)] if historical else ['-I'+str(ROOT/'libc/include'),'-I'+str(ROOT/'include')]
        command=flags+includes+['-D'+n+'=probe_'+n for n in renames]
        command+=['-c',str(source),'-o',str(obj)]
        compile_environment=os.environ.copy()
        if historical:
            compile_environment['MANGROVE_WINDOWS_PRESERVE_ASAN']='1'
        subprocess.run(command,check=True,env=compile_environment)
        selected_fixture=fixture
        if historical:
            selected_fixture=folder/'historical-test.c'
            selected_fixture.write_text(r'''#include <stdlib.h>
#include <string.h>
extern char *probe_strncat(char *, const char *, size_t);
int main(void) {
  char destination[8] = "a";
  char *source = malloc(2);
  if (!source) return 2;
  source[0] = 'b'; source[1] = 'c';
  (void)probe_strncat(destination, source, 2);
  free(source);
  return 0;
}
''')
        objects=[obj]
        if not historical:
            strtok_obj=folder/'strtok.o'
            subprocess.run(flags+includes+['-Dstrtok=probe_strtok','-c',
                str(ROOT/'libc/src/strtok.c'),'-o',str(strtok_obj)],check=True,
                env=compile_environment)
            objects.append(strtok_obj)
        subprocess.run(flags+[str(selected_fixture)]+[str(item) for item in objects]+
                        ['-o',str(binary)],check=True,env=compile_environment)
        result=subprocess.run([str(binary)],text=True,capture_output=True,timeout=15,
            env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
        if historical:
            assert result.returncode and 'AddressSanitizer: heap-buffer-overflow' in result.stderr,result.stderr
            if os.name == 'nt':
                executable = binary.with_suffix('.exe')
                frame = re.search(re.escape(binary.name) + r'(?:\.exe)?\+0x([0-9a-f]+)',
                                  result.stderr, re.IGNORECASE)
                assert frame, result.stderr
                objdump = shutil.which('objdump')
                nm = shutil.which('nm')
                assert objdump and nm, 'GNU objdump and nm are required for Windows ASan attribution'
                headers = subprocess.check_output([objdump, '-p', str(executable)],
                                                  text=True)
                image_base = re.search(r'ImageBase\s+([0-9a-f]+)', headers,
                                       re.IGNORECASE)
                assert image_base, headers
                pc = int(image_base.group(1), 16) + int(frame.group(1), 16)
                symbols = subprocess.check_output([nm, '-n', str(executable)],
                                                   text=True)
                text_symbols = []
                for line in symbols.splitlines():
                    entry = re.fullmatch(r'\s*([0-9a-fA-F]+)\s+([tT])\s+(\S+)', line)
                    if entry:
                        text_symbols.append((int(entry.group(1), 16),
                                             entry.group(3)))
                index = next((i for i, (_, name) in enumerate(text_symbols)
                              if name == 'probe_strncat'), None)
                assert index is not None, symbols
                start = text_symbols[index][0]
                end = next((address for address, _ in text_symbols[index + 1:]
                            if address > start), None)
                assert end is not None and start <= pc < end, \
                    f'ASan PC {hex(pc)} is outside probe_strncat [{hex(start)}, {hex(end or 0)})'
            else:
                assert 'probe_strncat' in result.stderr,result.stderr
            print('Historical production control: exact-bound source overread detected by ASan')
        else:
            assert not result.returncode and not result.stderr,result.stdout+result.stderr
            print(result.stdout,end='')
