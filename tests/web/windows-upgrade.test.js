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
  assert.match(guard, /Pop \$restart_host/);
  assert.match(hooks, /\$restart_host == 1\s+\$\{AndIf\} \$1 != 4[\s\S]*Start-Service -Name SoltstlanService/);
  assert.match(hooks, /IfFileExists [^\n]*nvprefs_undo\.json[^\n]+\s+nsExec::ExecToLog [^\n]*--restore-nvprefs-undo/);
});

test('deselecting firewall support uses the new managed cleanup code', () => {
  const assets = packaging('windows.cmake');
  const hooks = packaging('soltstlan.nsh');
  assert.match(assets, /install\(FILES [^)]*firewall\.ps1[^)]*delete-firewall-rule\.bat[^)]*COMPONENT assets\)/);
  assert.match(assets, /install\(FILES [^)]*add-firewall-rule\.bat[^)]*COMPONENT firewall\)/);
  assert.match(hooks, /\$firewall_was_installed == 1\s+!insertmacro SoltstlanRemoveFirewall/);
  assert.match(hooks, /!macro SoltstlanUninstall\s+!insertmacro SoltstlanRemoveFirewall/);
});

test('fresh installs autostart with an opt-out and upgrades honor the SCM mode', () => {
  const hooks = packaging('soltstlan.nsh');
  const config = packaging('windows_nsis.cmake');
  assert.match(packaging('windows.cmake'), /set\(CPACK_COMPONENT_AUTOSTART_DISABLED false\)/);
  assert.match(config, /SectionList "InitSection"[\s\S]*!insertmacro SoltstlanInitAutostart/);
  const init = hooks.split('!macro SoltstlanInitAutostart')[1].split('!macroend')[0];
  assert.match(init, /ReadRegDWORD \$1 HKLM "[^"]+SoltstlanService" "Start"\s+\$\{IfNot\} \$\{Errors\}/);
  assert.match(init, /\$1 == 2\s+!insertmacro SelectSection \$\{autostart\}\s+\$\{Else\}\s+!insertmacro UnselectSection/);
  assert.match(init, /"\/AUTOSTART="[\s\S]*\$1 == "0"\s+!insertmacro UnselectSection[\s\S]*\$1 == "1"\s+!insertmacro SelectSection[\s\S]*SetErrorLevel 87/);
  assert.match(hooks, /\$\{SectionIsSelected\} \$\{autostart\}[\s\S]*\$1 != 2[\s\S]*start= auto[\s\S]*StrCpy \$restart_host 1/);
  assert.match(hooks, /\$\{ElseIf\} \$1 == 2\s+nsExec::ExecToLog [^\n]+start= demand/);
});

test('only the explicit legacy build includes ViGEm and silent setup never launches it', () => {
  const compile = readFileSync('cmake/compile_definitions/windows.cmake', 'utf8');
  const modules = readFileSync('scripts/windows-submodules.sh', 'utf8');
  const hooks = packaging('soltstlan.nsh');
  assert.match(compile, /option\(SOLTSTLAN_ENABLE_VIGEM [^\n]+ OFF\)/);
  assert.doesNotMatch(compile.replace(/if\(SOLTSTLAN_ENABLE_VIGEM\)[\s\S]*?\nendif\(\)/g, ''), /ViGEmClient/);
  assert.match(modules, /--with-vigem \]\]; then\s+modules\+=\(third-party\/ViGEmClient\)/);
  const manifest = packaging('windows.cmake');
  assert.doesNotMatch(manifest.replace(/if\(SOLTSTLAN_ENABLE_VIGEM\)[\s\S]*?\nendif\(\)/, ''), /ViGEmBus|gamepad/i);
  assert.match(manifest, /CPACK_COMPONENT_GAMEPAD_DISABLED true/);
  assert.match(hooks, /!ifdef SOLTSTLAN_ENABLE_VIGEM\s+\$\{If\} \$\{SectionIsSelected\} \$\{gamepad\}\s+\$\{AndIfNot\} \$\{Silent\}/);
  assert.doesNotMatch(hooks.split('!macro SoltstlanUninstall')[1], /gamepad|vigem/i);
});
