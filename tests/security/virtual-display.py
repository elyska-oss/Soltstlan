"""Exercise the offline signer with a real unsigned Windows build."""

import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


signer = Path(__file__).resolve().parents[2] / 'scripts/virtual-display/test-sign.py'


def run(*args, reject=False):
    result = subprocess.run([sys.executable, signer, *args], capture_output=True, text=True)
    if (result.returncode != 0) != reject:
        raise AssertionError(f'Unexpected result for {args}: {result.stderr}')


def exercise(unsigned, scratch):
    package = scratch / 'package'
    run('sign', unsigned, package)
    run('sign', unsigned, package, reject=True)
    fingerprint = hashlib.sha256((package / 'SoltstlanVDA-test.cer').read_bytes()).hexdigest()
    run('verify', package, fingerprint)
    run('verify', package, '0' * 64, reject=True)

    for file in package.iterdir():
        original = file.read_bytes()
        data = bytearray(original)
        data[len(data) // 2] ^= 1
        file.write_bytes(data)
        run('verify', package, fingerprint, reject=True)
        file.write_bytes(original)
    run('verify', package, fingerprint)

    # A driver binary taken from a different build cannot be paired with
    # this catalog, even if both are signed together with a new key.
    wrong = scratch / 'wrong'
    shutil.copytree(unsigned, wrong)
    dll = wrong / 'SoltstlanVDA.dll'
    data = bytearray(dll.read_bytes())
    data[len(data) // 2] ^= 1
    dll.write_bytes(data)
    output = scratch / 'rejected'
    run('sign', wrong, output, reject=True)
    if output.exists():
        raise AssertionError('A failed signing attempt left a package behind')


def exercise_identity(unsigned, scratch):
    identity = scratch / 'identity'
    run('init', identity)
    run('init', identity, reject=True)
    cert = (identity / 'SoltstlanVDA-test.cer').read_bytes()
    fingerprint = hashlib.sha256(cert).hexdigest()
    credential = identity / 'soltstlan-vda.key.cred'
    if credential.stat().st_mode & 0o077 or b'PRIVATE KEY' in credential.read_bytes():
        raise AssertionError('Unexpected credential storage')
    for name in ('one', 'two'):
        target = scratch / name
        run('sign', unsigned, target, '--identity', identity, '--fingerprint', fingerprint)
        run('verify', target, fingerprint)
        if (target / 'SoltstlanVDA-test.cer').read_bytes() != cert:
            raise AssertionError('Signing identity changed')

    command = ['sign', unsigned, scratch / 'reject', '--identity', identity]
    run(*command, reject=True)
    run(*command, '--fingerprint', '0' * 64, reject=True)
    credential.chmod(0o644)
    run(*command, '--fingerprint', fingerprint, reject=True)
    credential.chmod(0o600)
    credential.write_bytes(b'invalid credential')
    run(*command, '--fingerprint', fingerprint, reject=True)
    if (scratch / 'reject').exists():
        raise AssertionError('Invalid identity produced a package')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        exercise(Path(sys.argv[1]), Path(tmp))
        if '--identity' in sys.argv[2:]:
            exercise_identity(Path(sys.argv[1]), Path(tmp))
            print('Identity reuse and credential failure checks passed')
    print('Offline test signing, pinning, tamper and mismatch checks passed')
