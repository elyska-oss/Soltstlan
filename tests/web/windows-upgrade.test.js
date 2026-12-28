import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const packaging = file => readFileSync('cmake/packaging/' + file, 'utf8');

test('silent upgrade skips the old uninstaller and stops the registered service before extraction', () => {
  const config = packaging('windows_nsis.cmake');
  const hooks = packaging('soltstlan.nsh');
  assert.match(config, /set\(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL OFF\)/);
  assert.ok(config.includes('set(nsis_hook "${CMAKE_CURRENT_LIST_DIR}/soltstlan.nsh")'));
  assert.ok(config.includes('cmake_path(NATIVE_PATH nsis_hook nsis_hook_native)'));
  assert.match(config, /!include [^\n]*\$\{nsis_hook_native\}[^\n]*\n\$\{component_marker\}/);
  const guard = hooks.split('SectionEnd')[0];
  assert.ok(guard.includes('UninstallString'));
  assert.ok(guard.includes('ImagePath'));
  assert.match(guard, /soltstlansvc\.exe.*stop_service wrong_path/);
  assert.match(guard, /Stop-Service -Name SoltstlanService -ErrorAction Stop/);
  assert.match(guard, /StrCmp \$0 0 done\s+Abort/);
});

test('deselecting firewall support uses the new managed cleanup code', () => {
  const assets = packaging('windows.cmake');
  const hooks = packaging('soltstlan.nsh');
  assert.match(assets, /install\(FILES [^)]*firewall\.ps1[^)]*delete-firewall-rule\.bat[^)]*COMPONENT assets\)/);
  assert.match(assets, /install\(FILES [^)]*add-firewall-rule\.bat[^)]*COMPONENT firewall\)/);
  assert.match(hooks, /\$firewall_was_installed == 1\s+!insertmacro SoltstlanRemoveFirewall/);
  assert.match(hooks, /!macro SoltstlanUninstall\s+!insertmacro SoltstlanRemoveFirewall/);
});

test('retained selections cannot re-enable a disabled service or launch a driver on silent upgrade', () => {
  const hooks = packaging('soltstlan.nsh');
  assert.match(hooks, /ReadRegDWORD \$1 HKLM "[^"]+SoltstlanService" "Start"/);
  assert.match(hooks, /\$autostart_was_installed != 1\s+\$\{OrIf\} \$1 == 2/);
  assert.match(hooks, /\$\{gamepad\}\s+\$\{AndIfNot\} \$\{Silent\}/);
});
