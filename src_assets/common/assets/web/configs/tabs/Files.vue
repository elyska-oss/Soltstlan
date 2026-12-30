<script setup>
const props = defineProps([
  'platform',
  'config'
])

const prefix = props.platform === 'windows' ? 'soltstlan' : 'sunshine'
const credentialsFile = props.platform === 'windows' ? 'credentials/credentials.json' : 'sunshine_state.json'
</script>

<template>
  <div id="files" class="config-page">
    <p class="alert alert-info">{{ $t('config.local_files_note') }}</p>
    <!-- Apps File -->
    <div class="mb-3">
      <label for="file_apps" class="form-label">{{ $t('config.file_apps') }}</label>
      <input type="text" class="form-control" id="file_apps" placeholder="apps.json" :value="config.file_apps" readonly />
      <div class="form-text">{{ $t('config.file_apps_desc') }}</div>
    </div>

    <!-- Credentials File -->
    <div class="mb-3">
      <label for="credentials_file" class="form-label">{{ $t('config.credentials_file') }}</label>
      <input type="text" class="form-control" id="credentials_file" :placeholder="credentialsFile" :value="config.credentials_file" readonly />
      <div class="form-text">{{ $t('config.credentials_file_desc') }}</div>
    </div>

    <!-- Log Path -->
    <div class="mb-3">
      <label for="log_path" class="form-label">{{ $t('config.log_path') }}</label>
      <input type="text" class="form-control" id="log_path" :placeholder="`${prefix}.log`" :value="config.log_path" readonly />
      <div class="form-text">{{ $t('config.log_path_desc') }}</div>
    </div>

    <!-- Private Key -->
    <div class="mb-3">
      <label for="pkey" class="form-label">{{ $t('config.pkey') }}</label>
      <input type="text" class="form-control" id="pkey" placeholder="credentials/cakey.pem" :value="config.pkey" readonly />
      <div class="form-text">{{ $t('config.pkey_desc') }}</div>
    </div>

    <!-- Certificate -->
    <div class="mb-3">
      <label for="cert" class="form-label">{{ $t('config.cert') }}</label>
      <input type="text" class="form-control" id="cert" placeholder="credentials/cacert.pem" :value="config.cert" readonly />
      <div class="form-text">{{ $t('config.cert_desc') }}</div>
    </div>

    <!-- State File -->
    <div class="mb-3">
      <label for="file_state" class="form-label">{{ $t('config.file_state') }}</label>
      <input type="text" class="form-control" id="file_state" :placeholder="`${prefix}_state.json`" :value="config.file_state" readonly />
      <div class="form-text">{{ $t('config.file_state_desc') }}</div>
    </div>

    <p id="allow_elevated_commands" v-if="platform === 'windows'">
      {{ $t('config.allow_elevated_commands') }}
      <code>allow_elevated_commands = {{ config.allow_elevated_commands }}</code>
    </p>
  </div>
</template>

<style scoped>

</style>
