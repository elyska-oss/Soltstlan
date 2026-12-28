<script setup>
import { computed, inject, onMounted, onUnmounted, reactive, ref } from 'vue'

defineProps({ conflicts: Array })
const i18n = inject('i18n')
const t = (key, params = {}) => i18n.t('physical_display.' + key, params)
const state = ref(null)
const loading = ref(true)
const pending = ref(false)
const failure = ref('')
const notice = ref('')
const editing = ref(false)
const draft = reactive({ tvId: '', plugId: '', hotkey: '', hdr: false })
const roles = ['tvId', 'plugId']
const letters = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ'
const preview = computed(() => state.value?.phase === 'preview')
const live = computed(() => ['streaming', 'reconnecting'].includes(state.value?.phase))
const profile = computed(() => editing.value ? draft : state.value)
const devices = computed(() => state.value?.devices ?? [])
const unique = id => id && devices.value.filter(item => item.id === id).length === 1
const cards = computed(() => roles.map(role => {
  const id = profile.value?.[role]
  return { role, id, device: unique(id) && devices.value.find(item => item.id === id) }
}))
const valid = computed(() => unique(draft.tvId) && unique(draft.plugId) && draft.tvId !== draft.plugId)
const shortId = id => id.replace(/[{}]/g, '').slice(-8)
const label = device => [device.name, device.connector, shortId(device.id), device.display].filter(Boolean).join(' · ')
function mode(value) {
  if (!value?.width || !value.height) return '—'
  return value.width + ' × ' + value.height + (value.millihertz ? ' · ' + value.millihertz / 1000 + '\u00a0Hz' : '')
}

let timer, notificationTimer, poll
let stopped = false
function notify(key) {
  clearTimeout(notificationTimer)
  notice.value = key
  notificationTimer = setTimeout(() => { notice.value = '' }, 5000)
}

// Only the host starts, confirms or rolls back a trial. Discard any in-flight
// read when submitting a command so stale state cannot undo its result.
async function refresh() {
  clearTimeout(timer)
  if (stopped || document.hidden || pending.value || poll) return
  poll = new AbortController()
  const timeout = setTimeout(() => poll.abort(), 10000)
  try {
    const response = await fetch('./api/physical-display', {
      cache: 'no-store', redirect: 'error', signal: poll.signal
    })
    const data = await response.json()
    if (!response.ok || !data.status) throw new Error()
    if (!pending.value && !stopped) {
      if (preview.value && data.phase !== 'preview') notify('ended')
      state.value = data
      if (preview.value || live.value) editing.value = false
    }
  } catch {
    if (!pending.value) state.value = null
  } finally {
    loading.value = false
    clearTimeout(timeout)
    poll = null
    schedule()
  }
}

function schedule() {
  clearTimeout(timer)
  if (stopped || document.hidden || pending.value) return
  const countdown = preview.value || state.value?.phase === 'reconnecting'
  timer = setTimeout(refresh, countdown ? 1000 : 4000)
}

async function command(action) {
  if (!state.value || pending.value) return
  const body = { action }
  if (action === 'preview') Object.assign(body, draft)
  if (action === 'confirm' || action === 'cancel') body.previewId = state.value.previewId
  if (action === 'lock' && live.value) {
    if (!window.confirm(t('confirm_takeover'))) return
    body.takeover = true
  }
  if (action === 'disable' && !window.confirm(t('confirm_disable'))) return
  pending.value = true
  poll?.abort()
  failure.value = notice.value = ''
  try {
    const response = await fetch('./api/physical-display', {
      method: 'POST', redirect: 'error', signal: AbortSignal.timeout(30000),
      headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body)
    })
    if (response.status === 401 || response.status === 403) throw new Error()
    const data = await response.json()
    if (!response.ok || !data.status) {
      failure.value = data.error || 'unavailable'
      return
    }
    state.value = data
    if (action === 'identify') notify('identified')
    else editing.value = false
    if (action === 'cancel') notify('canceled')
    if (action === 'confirm') notify('saved')
  } catch {
    state.value = null
  } finally {
    pending.value = false
    if (!state.value || failure.value) refresh()
    else schedule()
  }
}

function setup() {
  const { tvId, plugId, hotkey, hdr, enabled } = state.value
  Object.assign(draft, { tvId, plugId, hotkey: enabled ? hotkey : 'Ctrl+Alt+Shift+T', hdr })
  failure.value = notice.value = ''
  editing.value = true
}

onMounted(() => {
  if (location.hash === '#physical-display') document.getElementById('physical-display')?.scrollIntoView()
  document.addEventListener('visibilitychange', refresh)
  refresh()
})
onUnmounted(() => {
  stopped = true
  document.removeEventListener('visibilitychange', refresh)
  clearTimeout(timer)
  clearTimeout(notificationTimer)
  poll?.abort()
})
</script>

<template>
  <section id="physical-display" class="card my-4">
    <div class="card-body">
      <div class="d-flex flex-wrap align-items-center gap-2">
        <h2 class="h4 me-auto mb-0">{{ t('title') }}</h2>
        <button v-if="state && !preview && !editing && !live"
                class="btn btn-sm" :class="state.enabled ? 'btn-outline-secondary' : 'btn-primary'"
                :disabled="pending" @click="setup">{{ t(state.enabled ? 'edit' : 'setup') }}</button>
      </div>
      <div v-if="loading" class="spinner-border spinner-border-sm mt-2" role="status"></div>
      <div v-else-if="!state" class="mt-3" role="status">
        {{ t('offline') }}
        <button class="btn btn-sm btn-outline-secondary" @click="refresh">{{ t('refresh') }}</button>
      </div>
      <template v-else>
        <p v-if="!state.enabled && !editing" class="mb-0 mt-2 text-body-secondary">{{ t('intro') }}</p>
        <div v-if="failure || state.issue" class="alert alert-warning mt-3 mb-0" role="alert">
          {{ t('errors.' + (failure || state.issue)) }}
        </div>
        <p v-if="state.audioUnavailable" class="alert alert-warning mt-3 mb-0" role="status">{{ t('errors.audio_unavailable') }}</p>
        <p v-if="notice" class="mt-2 mb-0" role="status">{{ t(notice) }}</p>
        <p v-if="conflicts.length" class="mt-2 mb-0 small text-body-secondary">
          {{ t('conflicts', { settings: conflicts.join(', ') }) }}
          <a href="./config#av">{{ t('settings') }}</a>
        </p>
        <div v-if="preview" class="alert alert-warning mt-3 mb-0">
          <strong role="timer">{{ t('trial', { seconds: state.seconds }) }}</strong>
          <p class="mb-2">{{ t('check_tv') }}</p>
          <div class="d-flex flex-wrap gap-2">
            <button class="btn btn-primary" :disabled="pending || !state.seconds || !!state.issue" @click="command('confirm')">{{ t('confirm') }}</button>
            <button class="btn btn-secondary" :disabled="pending" @click="command('cancel')">{{ t('rollback') }}</button>
            <button v-if="state.issue" class="btn btn-outline-danger" :disabled="pending" @click="command('disable')">{{ t('disable') }}</button>
          </div>
        </div>
        <template v-else-if="editing">
          <div class="mt-3 d-flex flex-wrap align-items-center gap-2">
            <strong class="me-auto">{{ t('choose') }}</strong>
            <button class="btn btn-outline-secondary btn-sm" :disabled="pending || live" @click="command('identify')">
              {{ t('identify') }}
            </button>
          </div>
          <p class="my-2">{{ t('prepare') }}</p>
          <p v-if="devices.length < 2" class="mb-0 text-warning-emphasis">{{ t('errors.missing') }}</p>
        </template>
        <div v-else-if="state.enabled && state.phase !== 'error'" class="mt-3 d-flex align-items-center gap-2 flex-wrap">
          <strong class="me-auto">{{ t(state.locked ? 'locked' : 'automatic') }}</strong>
          <div class="btn-group" role="group" :aria-label="t('title')">
            <button class="btn" :class="state.locked ? 'btn-outline-secondary' : 'btn-primary'"
                    :aria-pressed="!state.locked" :disabled="pending || !state.locked" @click="command('auto')">
              {{ t('auto') }}
            </button>
            <button class="btn" :class="live ? 'btn-outline-danger' : state.locked ? 'btn-primary' : 'btn-outline-secondary'"
                    :aria-pressed="state.locked" :disabled="pending" @click="command('lock')">
              {{ t(live ? 'takeover' : state.locked ? 'restore' : 'lock') }}
            </button>
          </div>
        </div>
        <div v-if="editing || state.enabled || preview" class="display-panel p-3 mt-3 rounded-3">
          <p v-if="!editing" class="mb-3" role="status">{{ t('phase.' + state.phase, { seconds: state.seconds }) }}</p>
          <div class="targets">
            <section v-for="{ role, id, device } in cards" :key="role" class="target rounded-3 p-3"
                     :class="{ active: device?.active }">
              <h3 class="h6"><i class="fas me-2" :class="role === 'tvId' ? 'fa-tv' : 'fa-plug'" aria-hidden="true"></i>
                {{ t(role) }}
              </h3>
              <select v-if="editing" class="form-select mb-2" :id="role" :aria-label="t(role)" v-model="draft[role]"
                      :disabled="pending">
                <option value="">{{ t('select') }}</option>
                <option v-for="(item, index) in devices" :key="index" :value="item.id"
                        :disabled="!unique(item.id) || item.id === draft[role === 'tvId' ? 'plugId' : 'tvId']">
                  {{ label(item) }}
                </option>
              </select>
              <template v-if="id && !device">
                <strong>{{ t('unavailable') }}</strong>
                <div class="small">{{ id }}</div>
              </template>
              <template v-if="device">
                <div v-if="!editing" class="fw-semibold">{{ label(device) }}</div>
                <div>{{ t(device.primary ? 'primary' : device.active ? 'active' : 'inactive') }}</div>
                <div v-if="device.active" class="mt-1">
                  {{ t('desktop') }} · {{ mode(device.mode) }}
                  <span v-if="device.hdr != null"> · {{ device.hdr ? 'HDR' : 'SDR' }}</span>
                </div>
                <div v-if="device.signal?.width">{{ t('signal') }} · {{ mode(device.signal) }}</div>
                <details class="small mt-2">
                  <summary>{{ t('details') }}</summary>
                  <div>ID · {{ device.id }}</div>
                  <div v-if="role === 'tvId' && !editing && state.local?.width">
                    {{ t('local') }} · {{ mode(state.local) }}
                    <span v-if="state.localHdr != null"> · {{ state.localHdr ? 'HDR' : 'SDR' }}</span>
                  </div>
                  <div v-if="device.modes.length">
                    {{ t(device.active ? 'modes' : 'preferred') }}
                    <ul class="ps-3 mb-0">
                      <li v-for="(value, i) in device.modes" :key="i">{{ mode(value) }}</li>
                    </ul>
                  </div>
                </details>
              </template>
            </section>
          </div>
          <p v-if="live && !editing" class="mt-3 mb-0 small">
            {{ t('requested') }} · {{ mode(state.requested) }} · {{ state.requested.hdr ? 'HDR' : 'SDR' }}
            <span v-if="state.capture"> · {{ t('capture') }} · {{ state.capture }}</span>
          </p>
        </div>
        <div v-if="editing" class="mt-3">
          <label for="tv-hotkey" class="form-label">{{ t('hotkey') }}</label>
          <select id="tv-hotkey" class="form-select w-auto" v-model="draft.hotkey" :disabled="pending">
            <option value="">{{ t('none') }}</option>
            <option v-for="letter in letters" :key="letter">{{ 'Ctrl+Alt+Shift+' + letter }}</option>
          </select>
          <div class="form-check mt-3">
            <input class="form-check-input" id="plug-hdr" type="checkbox" v-model="draft.hdr" :disabled="pending">
            <label class="form-check-label" for="plug-hdr">{{ t('hdr') }}</label>
          </div>
          <p class="small text-body-secondary mt-2">{{ t('guidance') }}</p>
          <p>{{ t('test') }}</p>
          <div class="d-flex flex-wrap gap-2">
            <button class="btn btn-primary" :disabled="pending || !valid || live" @click="command('preview')">
              {{ t('preview') }}
            </button>
            <button class="btn btn-outline-secondary" :disabled="pending" @click="editing = false">{{ t('close') }}</button>
          </div>
        </div>
        <div v-else-if="state.enabled && !preview" class="mt-3 d-flex flex-wrap gap-2 align-items-center">
          <span v-if="state.hotkey" class="small me-auto" :class="{ 'text-warning-emphasis': !state.hotkeyActive }">
            {{ t(state.hotkeyActive ? 'shortcut' : 'unregistered') }} <kbd>{{ state.hotkey }}</kbd>
          </span>
          <button v-if="!live" class="btn btn-sm btn-outline-danger ms-auto" :disabled="pending" @click="command('disable')">
            {{ t('disable') }}
          </button>
        </div>
      </template>
    </div>
  </section>
</template>

<style scoped>
.display-panel {
  background: #163f3e;
  color: #f3fbf7;
}
.targets {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: .75rem;
}
.target {
  overflow-wrap: anywhere;
  background: #275351;
}
.target.active {
  background: #e3f8ce;
  color: #173f31;
}
.target details ul {
  max-height: 10rem;
  overflow-y: auto;
}
@media (max-width: 767px) {
  .targets {
    grid-template-columns: minmax(0, 1fr);
  }
}
</style>
