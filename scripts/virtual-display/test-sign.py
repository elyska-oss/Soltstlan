"""Sign only an isolated SoltstlanVDA test build. No certificate store access."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


DLL = 'SoltstlanVDA.dll'
INF = 'SoltstlanVDA.inf'
CAT = 'soltstlanvda.cat'
CERT = 'SoltstlanVDA-test.cer'
CREDENTIAL = 'soltstlan-vda.key.cred'
CREDS = ['systemd-creds', '--user', '--name=' + CREDENTIAL]


def check_files(folder, expected):
    if {p.name for p in folder.iterdir()} != expected or any(
            p.is_symlink() or not p.is_file() for p in folder.iterdir()):
        raise ValueError(f'Expected only regular files: {sorted(expected)}')


def check_inf(folder):
    text = Path(__file__).with_name(INF).read_text(encoding='utf-8')
    expected = b'\xff\xfe' + text.replace('\n', '\r\n').encode('utf-16-le')
    if (folder / INF).read_bytes() != expected:
        raise ValueError('The INF differs from the reviewed test descriptor')


def verify(folder, fingerprint):
    check_files(folder, {DLL, INF, CAT, CERT})
    cert = folder / CERT
    if hashlib.sha256(cert.read_bytes()).hexdigest() != fingerprint.lower():
        raise ValueError('Unexpected test certificate')
    with tempfile.TemporaryDirectory() as tmp:
        pem = Path(tmp) / 'public.pem'
        subprocess.run(['openssl', 'x509', '-inform', 'DER', '-in', cert, '-out', pem], check=True)
        subprocess.run(['openssl', 'verify', '-check_ss_sig', '-CAfile', pem, pem], check=True)
        # Only this verifier uses the pinned test leaf. No system trust is added.
        command = ['osslsigncode', 'verify', '-CAfile', pem, '-ignore-cdp',
                   '-require-leaf-hash', 'sha256:' + fingerprint]
        dll = subprocess.check_output([*command, '-in', folder / DLL], text=True)
        subprocess.run([*command, '-catalog', folder / CAT, '-in', folder / DLL], check=True)
        catalog = subprocess.check_output([*command, '-verbose', '-in', folder / CAT], text=True)
    # WDK 26100 emits one lookup alias and one SHA-256 member per file.
    # osslsigncode 2.9 lists the OS attribute as a second file name.
    # Fail closed if the listing changes or contains unexpected members.
    pe = re.search(r'^Calculated message digest\s*:\s*([0-9A-F]{64})\s*$', dll, re.M)
    if not pe:
        raise ValueError('Missing SHA-256 Authenticode digest')
    info = catalog.split('Catalog members:', 1)[1].split('Signature Index:', 1)[0].strip()
    actual = [block.splitlines() for block in info.split('\n\n')]
    actual = [[line.strip() for line in block] for block in actual]
    expected = []
    for name, digest in ((DLL, pe[1]), (INF, hashlib.sha256((folder / INF).read_bytes()).hexdigest().upper())):
        alias = ['File name: 2:10.0', f'File name: {name.lower()}']
        expected.extend([alias, alias + ['Hash algorithm: SHA256', f'Message digest: {digest}']])
    if sorted(actual) != sorted(expected):
        raise ValueError('Unexpected files or digests in the signed catalog')


def generate(key, pem, days):
    fd = key.fileno()
    subprocess.run([
        'openssl', 'req', '-x509', '-newkey', 'rsa:3072', '-sha256', '-noenc',
        '-days', str(days), '-subj', '/CN=Soltstlan Virtual Display (Test Only)',
        '-addext', 'basicConstraints=critical,CA:FALSE',
        '-addext', 'keyUsage=critical,digitalSignature',
        '-addext', 'extendedKeyUsage=codeSigning',
        '-keyout', f'/proc/self/fd/{fd}', '-out', pem,
    ], pass_fds=(fd,), check=True, stderr=subprocess.PIPE)


def identity_path(path):
    path = path.resolve()
    if any((folder / '.git').exists() for folder in (path, *path.parents)):
        raise ValueError('Keep the signing identity outside any Git checkout')
    return path


def initialize(path):
    identity = identity_path(path)
    if identity.exists():
        raise FileExistsError(identity)
    with tempfile.TemporaryDirectory(dir=identity.parent) as tmp:
        folder = Path(tmp)
        pem = folder / 'public.pem'
        with os.fdopen(os.memfd_create('vda-init'), 'w+b') as key:
            generate(key, pem, 1826)
            key.seek(0)
            with (folder / CREDENTIAL).open('xb') as encrypted:
                os.fchmod(encrypted.fileno(), 0o600)
                subprocess.run([*CREDS, '--with-key=host', 'encrypt', '-', '-'],
                               stdin=key, stdout=encrypted, check=True)
        cert = folder / CERT
        subprocess.run(['openssl', 'x509', '-in', pem, '-outform', 'DER', '-out', cert], check=True)
        pem.unlink()
        fingerprint = hashlib.sha256(cert.read_bytes()).hexdigest()
        folder.rename(identity)
        print(f'Driver certificate SHA-256: {fingerprint}')


def unlock(identity, pin, key, pem):
    folder = identity_path(identity)
    check_files(folder, {CERT, CREDENTIAL})
    for path in (folder, folder / CREDENTIAL):
        stat = path.stat()
        if stat.st_uid != os.getuid() or stat.st_mode & 0o077:
            raise PermissionError('Use a private, owner-only signing identity')
    cert = (folder / CERT).read_bytes()
    if hashlib.sha256(cert).hexdigest() != pin.lower():
        raise ValueError('Driver identity does not match the approved fingerprint')
    subprocess.run(['openssl', 'x509', '-inform', 'DER', '-out', pem], input=cert, check=True)
    subprocess.run([*CREDS, 'decrypt', folder / CREDENTIAL, '-'], stdout=key, check=True)
    key.seek(0)


def sign(source, output, identity=None, pin=None):
    if output.exists() or output.is_symlink():
        raise FileExistsError(output)
    check_files(source, {DLL, INF, CAT})
    check_inf(source)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        stage = Path(tmp)
        shutil.copyfile(source / INF, stage / INF)
        pem = stage / 'public.pem'
        # A persistent key only enters the signing process through an
        # anonymous descriptor. Never put it in the guest or the output.
        with os.fdopen(os.memfd_create('vda-test'), 'w+b') as key:
            fd = key.fileno()
            path = f'/proc/self/fd/{fd}'
            if identity:
                unlock(identity, pin, key, pem)
            else:
                generate(key, pem, 365)
            for name in (DLL, CAT):
                subprocess.run(['osslsigncode', 'sign', '-h', 'sha256', '-certs', pem,
                                '-key', path, '-in', source / name, '-out', stage / name],
                               pass_fds=(fd,), check=True)
        subprocess.run(['openssl', 'x509', '-in', pem, '-outform', 'DER',
                        '-out', stage / CERT], check=True)
        pem.unlink()
        fingerprint = hashlib.sha256((stage / CERT).read_bytes()).hexdigest()
        verify(stage, pin or fingerprint)
        stage.rename(output)
        print(f'Test certificate SHA-256: {fingerprint}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    init = commands.add_parser('init')
    init.add_argument('identity', type=Path)
    build = commands.add_parser('sign')
    build.add_argument('unsigned', type=Path)
    build.add_argument('output', type=Path)
    build.add_argument('--identity', type=Path)
    build.add_argument('--fingerprint')
    check = commands.add_parser('verify')
    check.add_argument('package', type=Path)
    check.add_argument('fingerprint')
    args = parser.parse_args()
    if args.action == 'init':
        initialize(args.identity)
    elif args.action == 'sign':
        if bool(args.identity) != bool(args.fingerprint):
            parser.error('Specify --identity and --fingerprint together')
        sign(args.unsigned, args.output, args.identity, args.fingerprint)
    else:
        verify(args.package, args.fingerprint)
