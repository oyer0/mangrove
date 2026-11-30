#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""One disposable native clipboard and two-editor workflow, using existing QMP/media helpers."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
from ovmf_firmware import default_path
import time
import zlib
import struct

ROOT = Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'tests/shared'))
import artifact_lifecycle as artifacts
import qemu_accel
import guest_mgfs_test as guest
import guest_secondary_test as secondary

SOURCE = 'hello clipboard 🌱\nsecond line\n'.encode()
CLIENT_TEXT = 'native client 🌱\nsecond row\tend'.encode()
SEARCH_SOURCE = b'needle first line\nmiddle line\nneedle second line\n'
SPACED_TEXT = b'quoted filename probe\n'
CLASSIC_RGB = (
    '000000', '800000', '008000', '808000', '000080', '800080', '008080', 'c0c0c0',
    '808080', 'ff0000', '00ff00', 'ffff00', '0000ff', 'ff00ff', '00ffff', 'ffffff',
)


def png(ppm, destination):
    header, dimensions, maximum, pixels = ppm.read_bytes().split(b'\n', 3)
    width, height = map(int, dimensions.split())
    if header != b'P6' or maximum != b'255' or len(pixels) != width*height*3:
        raise ValueError('invalid framebuffer snapshot')
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind+data))
    rows = b''.join(b'\0'+pixels[row*width*3:(row+1)*width*3] for row in range(height))
    destination.write_bytes(b'\x89PNG\r\n\x1a\n' +
        chunk(b'IHDR', struct.pack('>IIBBBBB',width,height,8,2,0,0,0)) +
        chunk(b'IDAT',zlib.compress(rows)) + chunk(b'IEND',b''))


def check_about_pixels(path, text, prompt):
    _, dimensions, _, pixels = path.read_bytes().split(b'\n', 3)
    width, height = map(int, dimensions.split())
    glyph_height, row_height, _, columns = guest.screen_geometry(width, height)
    rows = text.rstrip().splitlines()
    info_column = 42
    if columns < info_column + 16 or rows[-1] != prompt:
        raise ValueError('About capture does not have a wide layout and a following prompt')
    shell = next(row for row, line in enumerate(rows) if line[info_column:].startswith('Shell'))
    if len(rows) - 1 <= shell + 3:
        raise ValueError('Shoot prompt overlaps About swatches')

    def pixel_rows(column, row, pixel_width, pixel_height):
        x = 10 + 8 * column
        y = 10 + row_height * row
        for line in range(y, y + pixel_height):
            start = (line * width + x) * 3
            yield pixels[start:start + pixel_width * 3]

    if not all(line == bytes(8 * 16 * 3)
               for line in pixel_rows(info_column, shell + 1, 8 * 16, row_height)):
        raise ValueError('About has no blank palette separator below the information column')
    for index, rgb in enumerate(CLASSIC_RGB):
        wanted = bytes.fromhex(rgb) * 16
        column = info_column + 2 * (index % 8)
        row = shell + 2 + index // 8
        if not all(line == wanted for line in pixel_rows(column, row, 16, row_height)):
            raise ValueError(f'About swatch {index} differs from a contiguous {rgb} rectangle')
    prompt_pixels = b''.join(pixel_rows(0, len(rows) - 1, len(prompt) * 8, glyph_height))
    colors = {prompt_pixels[i:i+3].hex() for i in range(0, len(prompt_pixels), 3)}
    if colors != {'000000', '00ff00'}:
        raise ValueError(f'default Shoot prompt has unexpected colors {sorted(colors)}')
    return {'framebuffer': [width, height], 'swatches': [8, 2],
            'swatch_pixels': [16, row_height], 'info_column': info_column,
            'palette_rgb': CLASSIC_RGB, 'prompt_rgb': '00ff00'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    workload = parser.add_mutually_exclusive_group()
    workload.add_argument('--large', action='store_true', help='exercise 8 MiB Reed documents and cross-editor clipboard edits')
    workload.add_argument('--sessions', action='store_true',
                          help='exercise Reed/client interop and same-user logout and login')
    workload.add_argument('--interactive', action='store_true',
                          help='exercise integrated login, console, Shoot, Reed and clipboard use')
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--accel', choices=('kvm','tcg','whpx','hvf'))
    parser.add_argument('--qemu', default='qemu-system-x86_64')
    parser.add_argument('--ovmf-code', type=Path, default=default_path('code'))
    parser.add_argument('--ovmf-vars', type=Path, default=default_path('vars'))
    artifacts.add_retention_argument(parser)
    args = parser.parse_args()
    args.sessions = args.sessions or args.interactive
    if args.accel is None:
        args.accel = qemu_accel.select_default_accel(args.qemu)
    source = SOURCE
    if args.large:
        # Valid UTF-8, moderate logical lines, exact non-round content size.
        source = SOURCE + (b'large document contents 0123456789\n' * 270000)[:8*1024*1024]

    error = qemu_accel.accel_error(args.accel, qemu=args.qemu)
    if error: parser.error(error)
    build = args.build_dir.resolve()
    if any(',' in str(p) or '\n' in str(p) for p in (build,args.output,args.ovmf_code,args.ovmf_vars)):
        parser.error('QEMU paths cannot contain comma or newline')
    workspace = artifacts.ArtifactWorkspace(args.output, name='guest-clipboard', retain=args.retain_artifacts)
    work = workspace.path
    report = {'status':'INCOMPLETE', 'accel':args.accel,'cpus':2,
              'kernel_sha256':guest.digest(build/'Mangrove/pith.elf'),
              'payload_sha256':{name:guest.digest(build/name/(name+'.elf'))
                  for name in ('clipd','cliptest','reed','shoot')},
              'actions':[], 'observations':[], 'large_documents':args.large,
              'session_workflow':args.sessions, 'interactive_workflow':args.interactive}
    process = qmp = None
    try:
        disk = guest.create_disk(work,build,'0123456789abcdef',power_history_smoke=True,
                                 manual_login=args.sessions)
        workspace.set_failure_media(disk)
        image = bytearray((work/'initial-root.img').read_bytes())
        guest.install(image,2,'cliptest',(build/'cliptest/cliptest.elf').read_bytes())
        if args.interactive:
            probe = build/'terminal-owner-probe/terminal-owner-probe.elf'
            guest.install(image, 2, 'terminal-owner-probe', probe.read_bytes())
            report['payload_sha256']['terminal-owner-probe'] = guest.digest(probe)
            secondary.install(image, 6, 'hello world!', SPACED_TEXT, owner=1000, permissions=3)
        secondary.install(image,6,'clip-source.txt',source,owner=1000,permissions=3)
        secondary.install(image,6,'clip-target.txt',b'TARGET\n',owner=1000,permissions=3)
        if not args.sessions or args.interactive:
            secondary.install(image,6,'search-next.txt',SEARCH_SOURCE,
                              owner=1000,permissions=3)
        if not args.sessions:
            secondary.install(image,6,'search-prev.txt',SEARCH_SOURCE,
                              owner=1000,permissions=3)
        (work/'initial-root.img').write_bytes(image)
        guest.check_image(build,work/'initial-root.img',work/'prepared-check.log')
        with disk.open('r+b') as stream: stream.seek(guest.ROOT_OFFSET);stream.write(image)
        variables = work/'vars.fd'
        shutil.copyfile(args.ovmf_vars,variables)
        guest.sync_image_for_boot(disk);guest.sync_image_for_boot(variables)
        invocation = [args.qemu,'-machine','q35','-accel',args.accel,
            '-cpu','host' if args.accel=='kvm' else 'max','-smp','2','-m','512M',
            '-rtc','base=utc,clock=vm','-display','none','-qmp','stdio',
            '-serial',f'file:{work}/serial.log','-debugcon',f'file:{work}/debugcon.log',
            '-drive',f'if=pflash,format=raw,readonly=on,file={args.ovmf_code}',
            '-drive',f'if=pflash,format=raw,file={variables}',
            '-drive',f'id=usb,file={disk},format=raw,if=none',
            '-device','qemu-xhci,id=xhci','-device','usb-kbd,bus=xhci.0,port=1',
            '-device','usb-storage,bus=xhci.0,port=2,drive=usb,bootindex=1',
            '-no-reboot','-no-shutdown']
        (work/'command.json').write_text(json.dumps(invocation,indent=2))
        with (work/'qemu.log').open('wb') as log:
            process = subprocess.Popen(invocation,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=log,bufsize=0)
        qmp = guest.QMP(process)
        overall_deadline = time.monotonic()+(600 if args.large else 300)
        def screen():
            if time.monotonic() >= overall_deadline: raise TimeoutError("workflow deadline")
            failure = guest.kernel_failure(work)
            if failure: raise RuntimeError(failure)
            path = work/'poll.ppm'
            qmp.screendump(path)
            return guest.screen_text(path)
        def wait(predicate, description='framebuffer condition',
                 timeout=90 if args.large else 45):
            deadline=min(time.monotonic()+timeout,overall_deadline)
            while time.monotonic()<deadline:
                text=screen();(work/'poll.txt').write_text(text)
                if predicate(text):return text
                time.sleep(.05)
            raise TimeoutError(description + ' not observed')
        prompt='developer ~:'
        def at_prompt(text): return text.rstrip().splitlines()[-1:]==[prompt]
        def key(code):
            code = {'?':'shift-slash','\b':'backspace'}.get(code, code)
            result=qmp.call('human-monitor-command',{'command-line':f'sendkey {code} 30'})
            if result:raise RuntimeError(result)
            report['actions'].append(code)
            # Let this emulated USB press include a release before the next key.
            time.sleep(.05)
        def capture(name, predicate):
            text=wait(predicate)
            (work/(name+'.txt')).write_text(text)
            png(work/'poll.ppm',work/(name+'.png'))
            report['observations'].append(name)
            return text
        def type_input(text, prefix='', active_prompt=prompt):
            def expect_input(value):
                expected = (active_prompt + ' ' + prefix + value).rstrip()
                wait(lambda t:t.rstrip().splitlines()[-1:]==[expected],
                     'input echo for ' + expected)
            for index,char in enumerate(text):
                expect_input(text[:index])
                key({'/':'slash',' ':'spc','.':'dot','-':'minus','>':'shift-dot',
                     '=':'equal'}.get(char,char))
            expect_input(text)
        def command(text, complete=True):
            type_input(text)
            key('ret')
            if complete:wait(at_prompt,timeout=180,
                             description='Shoot prompt after command')
        def editor_command(text):
            key('slash')
            for char in text:key(char)
            key('ret')

        def login():
            wait(lambda t:t.rstrip().endswith('Username:'), 'username prompt', timeout=90)
            for char in 'developer': key(char)
            wait(lambda t:t.rstrip().endswith('Username: developer'), 'username echo')
            key('ret')
            wait(lambda t:t.rstrip().endswith('Password:'), 'password prompt')
            for char in 'mangrove': key(char)
            wait(lambda t:t.rstrip().endswith('Password: ********'), 'masked password echo')
            key('ret')
            wait(at_prompt, 'Shoot prompt after authentication')

        def show_listing_and_edit():
            command('clear')
            command('about')
            text = capture('about-and-prompt', lambda t:at_prompt(t) and 'Shell' in t and 'Display' in t)
            report['appearance'] = check_about_pixels(work/'poll.ppm', text, prompt)

            type_input('say stge')
            key('left');key('left');key('a');key('end')
            edited = 'say stage > /temp/edit-check.txt'
            type_input(' > /temp/edit-check.txt', prefix='say stage')
            key('ret');wait(at_prompt, 'prompt after edited command')
            type_input('ty')
            key('up')
            wait(lambda t:t.rstrip().endswith(prompt+' '+edited), 'history recalled edited command')
            key('down')
            wait(lambda t:t.rstrip().endswith(prompt+' ty'), 'history restored the draft')
            key('tab')
            type_input(' /temp/edit-check.txt', prefix='type')
            key('ret')
            capture('shoot-edit-history-completion', lambda t:at_prompt(t) and 'stage' in t.splitlines())

            command('list /temp')
            capture('list-quoted-filename', lambda t:at_prompt(t) and "'hello world!'" in t)
            type_input('type /temp/hel')
            key('tab')
            wait(lambda t:t.rstrip().endswith(r'type /temp/hello\ world!'), 'escaped path completion')
            key('ret')
            capture('shoot-completed-filename', lambda t:at_prompt(t) and
                    'quoted filename probe' in t.splitlines())
            command('type /temp/missing-acceptance-file')
            capture('shoot-invalid-path', lambda t:at_prompt(t) and
                    any('missing-acceptance-file' in line and 'Could not' in line
                        for line in t.splitlines()))

            command('wait 30',False)
            time.sleep(.25)
            key('ctrl-c')
            capture('foreground-child-interrupted', lambda t:at_prompt(t) and
                    'Could not wait: interrupted.' in t)

            command('say normal screen witness')
            command('/bin/terminal-owner-probe',False)
            capture('alternate-owner-before-crash', lambda t:'alternate owner ready' in t and
                    'normal screen witness' not in t)
            key('x')
            capture('alternate-owner-recovered', lambda t:at_prompt(t) and
                    'terminal-owner-probe: PASS owner crashed' in t and
                    'normal screen witness' in t and 'alternate owner ready' not in t)

        def isolate_logout():
            command('clear')
            command('say retiredscrollmarker')
            command('type /share/info/shoot')
            wait(lambda t:at_prompt(t) and 'retiredscrollmarker' not in t, 'prior marker scrolled off live')
            key('alt-pgup')
            capture('old-session-scrollback', lambda t:'retiredscrollmarker' in t)
            key('alt-pgdn');wait(at_prompt, 'return live before logout')
            command('history -a')
            command('/bin/cliptest prepare > /temp/clip-prepare.log')
            for line, line_prompt in (('if 1 == 1', prompt), ('wait 4', '...>'),
                                      ('exit', '...>'), ('end', '...>')):
                type_input(line, active_prompt=line_prompt)
                key('ret')
            time.sleep(.25)
            for char in 'retiredinput': key(char)
            capture('logged-out', lambda t:t.strip()=='Username:')
            time.sleep(.25)
            if screen().strip() != 'Username:':
                raise ValueError('queued retired input reached the next login')
            login()
            command('/bin/cliptest relogin > /temp/clip-relogin.log')
            command('type /share/info/shoot')
            key('alt-pgup')
            oldest = capture('new-session-scrollback', lambda t:'NAME' in t and not at_prompt(t))
            if 'retiredscrollmarker' in oldest:
                raise ValueError('retired session output remained in oldest scrollback')
            key('alt-pgdn');wait(at_prompt, 'return live after session isolation check')

        if args.sessions:
            login()
            if args.interactive:
                show_listing_and_edit()
        else:
            wait(at_prompt,timeout=90,description='initial Shoot prompt')
            command('/bin/cliptest suite > /temp/cliptest.log')
            capture('suite-returned',at_prompt)
        command('reed /temp/clip-source.txt',False)
        if args.large:
            wait(lambda t:'NORMAL' in t and '/temp/clip-source.txt' in t);key('g')
        capture('source-open',lambda t:'hello clipboard' in t and 'NORMAL' in t)
        key('alt-s');capture('source-selection',lambda t:'SELECT-CHAR' in t)
        key('c');capture('source-copy',lambda t:'Copied to clipboard.' in t)
        if not args.sessions:
            key('alt-s');key('x');capture('source-cut',lambda t:'Cut to clipboard.' in t and 'hello clipboard' not in t)
            key('u')
            if args.large:
                wait(lambda t:'NORMAL' in t and 'Opened.' not in t);key('g')
            capture('source-undo',lambda t:'hello clipboard' in t and 'NORMAL' in t)
        editor_command('q');wait(at_prompt)
        if args.sessions:
            command('/bin/cliptest exchange > /temp/clip-exchange.log')
        command('reed /temp/clip-target.txt',False)
        capture('target-open',lambda t:'TARGET' in t and 'NORMAL' in t)
        key('alt-s');key('v')
        if args.large:
            wait(lambda t:'Pasted from clipboard.' in t);key('g')
        pasted = 'native client' if args.sessions else 'hello clipboard'
        capture('target-paste',lambda t:pasted in t and 'Pasted from clipboard.' in t)
        if not args.sessions:
            key('u');capture('target-undo',lambda t:'TARGET' in t and 'hello clipboard' not in t)
            key('shift-u')
            if args.large:
                wait(lambda t:'NORMAL' in t and 'TARGET' not in t);key('g')
            capture('target-redo',lambda t:'hello clipboard' in t and 'TARGET' not in t)
        editor_command('s');capture('target-saved',lambda t:'Saved' in t)
        editor_command('q');wait(at_prompt)
        if not args.sessions:
            command('reed /temp/clip-target.txt',False)
            if args.large:
                wait(lambda t:'NORMAL' in t and '/temp/clip-target.txt' in t);key('g')
            capture('target-reopened',lambda t:'hello clipboard' in t and 'NORMAL' in t)
            editor_command('q');wait(at_prompt)

        def open_search_file(name):
            command('reed /temp/' + name,False)
            return wait(lambda t:'NORMAL' in t and name in t)

        def enter_search(query, edit_query=False):
            key('?')
            wait(lambda t:'Find:' in t,'incremental search prompt')
            for character in query:
                key(character)
            wait(lambda t:'Find: ' + query in t,'search query displayed')
            if edit_query:
                key('backspace')
                wait(lambda t:'Find: needl' in t,'edited search query')
                key('e')
                wait(lambda t:'Find: needle' in t,'corrected search query')
            key('ret')
            return wait(lambda t:'SEARCH' in t and 'Find:' not in t,
                        'accepted query in Search mode')

        if not args.sessions or args.interactive:
            open_search_file('search-next.txt')
            enter_search('needlx',edit_query=True)
            key('n')
            key('n')
            key('esc')
            wait(lambda t:'NORMAL' in t and 'Find:' not in t,
                 'Escape exits Search mode')
            key('i')
            wait(lambda t:'INSERT' in t,'ordinary Insert input after Search')
            key('shift-x')
            wait(lambda t:'needleX second line' in t and 'INSERT' in t,
                 'ordinary text input after Search')
            key('esc')
            editor_command('s')
            capture('search-next-saved',
                    lambda t:'Saved opened file.' in t and 'NORMAL' in t)
            editor_command('q');wait(at_prompt)

        if args.interactive:
            open_search_file('search-next.txt')
            capture('search-file-reopened', lambda t:'needleX second line' in t and 'NORMAL' in t)
            editor_command('q');wait(at_prompt)

        if not args.sessions:
            open_search_file('search-prev.txt')
            enter_search('needle')
            key('n')
            key('b')
            key('b')
            key('esc')
            wait(lambda t:'NORMAL' in t and 'Find:' not in t,
                 'Search mode exits after reverse navigation')
            key('i')
            wait(lambda t:'INSERT' in t,'ordinary editing after reverse search')
            key('shift-y')
            wait(lambda t:'needleY first line' in t and 'INSERT' in t,
                 'ordinary editing at previous match')
            key('esc')
            editor_command('s')
            capture('search-prev-saved',
                    lambda t:'Saved opened file.' in t and 'NORMAL' in t)
            editor_command('q');wait(at_prompt)

        if args.sessions:
            if args.interactive:
                isolate_logout()
            else:
                command('/bin/cliptest prepare > /temp/clip-prepare.log')
                command('exit',False)
                capture('logged-out',lambda t:t.strip()=='Username:')
                login()
                command('/bin/cliptest relogin > /temp/clip-relogin.log')

        command('say clipboard-restored')
        capture('shoot-restored',lambda t:at_prompt(t) and 'clipboard-restored' in t)
        command('/bin/shutdown',False)
        deadline=time.monotonic()+30
        while time.monotonic()<deadline:
            if qmp.call('query-status').get('status')=='shutdown':break
            time.sleep(.05)
        else:raise TimeoutError('orderly shutdown not observed')
        qmp.call('quit');process.wait(timeout=10)
        if process.returncode:raise RuntimeError('QEMU failed')
        with disk.open('rb') as stream:
            stream.seek(guest.ROOT_OFFSET);image=stream.read(guest.PART_BYTES)
        stopped=work/'stopped-root.img';stopped.write_bytes(image)
        guest.check_image(build,stopped,work/'stopped-check.log')
        def root_bytes(name):
            path = name if name.startswith('/') else '/temp/' + name
            return guest.payload(image, guest.find(image, path)[1])

        def check_log(name, marker):
            result = root_bytes(name).decode()
            (work / name).write_text(result)
            if not any(line.startswith(marker) for line in result.splitlines()) or 'FAIL' in result:
                raise ValueError(f'native clipboard check failed in {name}: {result}')
            return result

        def check_bytes(name, expected):
            actual = root_bytes(name)
            if actual != expected:
                raise ValueError(f'{name}: expected {len(expected)} bytes with SHA-256 '
                                 f'{hashlib.sha256(expected).hexdigest()}, got {len(actual)} '
                                 f'with SHA-256 {hashlib.sha256(actual).hexdigest()}')
            return hashlib.sha256(actual).hexdigest()

        # Reed copies editable bytes and retains the target's final-newline policy.
        if args.interactive:
            history = root_bytes('/home/developer/.state/shoot/history')
            if b'say stage > /temp/edit-check.txt' not in history.splitlines():
                raise ValueError('edited command is missing from persisted Shoot history')
            (work/'shoot-history.txt').write_bytes(history)
            report['persisted_sha256'] = {
                'edit-check.txt': check_bytes('edit-check.txt', b'stage\n'),
                'search-next.txt': check_bytes('search-next.txt', SEARCH_SOURCE.replace(
                    b'needle second', b'needleX second')),
                'hello world!': check_bytes('hello world!', SPACED_TEXT),
            }
        if args.sessions:
            logs = {name: check_log(f'clip-{name}.log', f'cliptest: PASS {marker}')
                    for name, marker in (('exchange', 'exchange'),
                                         ('prepare', 'prepared logout'),
                                         ('relogin', 'relogin'))}
            report.update(native_checks=logs,
                          reed_to_client_sha256=check_bytes('clip-from-reed.txt',
                                                            source.removesuffix(b'\n')),
                          client_to_reed_sha256=check_bytes('clip-target.txt', CLIENT_TEXT+b'\n'))
            check_bytes('clip-source.txt', source)
        else:
            result = check_log('cliptest.log', 'cliptest: PASS publisher-exit, 8-MiB')
            saved = source if source.endswith(b'\n') else source + b'\n'
            expected_search = {
                'search-next.txt': SEARCH_SOURCE.replace(b'needle second',b'needleX second'),
                'search-prev.txt': SEARCH_SOURCE.replace(b'needle first',b'needleY first'),
            }
            report.update(native_suite=result, source_bytes=len(source), saved_bytes=len(saved),
                          source_sha256=check_bytes('clip-source.txt', source),
                          saved_sha256=check_bytes('clip-target.txt', saved),
                          reed_search='PASS: query edit, n/b navigation, boundaries, Escape and normal input',
                          search_files_sha256={name:check_bytes(name, data)
                                               for name,data in expected_search.items()})
        report.update(status='PASS', smp=guest.inspect_smp_boot(disk,2),independent_mgfs='PASS')
    except Exception as error:
        report['status']='FAIL';report['error']=str(error)
    finally:
        if process is not None:artifacts.terminate_and_reap(process)
        report=workspace.finish(report,verified=report['status']=='PASS')
        print(json.dumps(report,indent=2),flush=True)
    return 0 if report['status']=='PASS' else 1

if __name__=='__main__':sys.exit(main())
