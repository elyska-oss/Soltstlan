<script setup>
import { onMounted, onUnmounted, ref } from 'vue'
import { driverMessage, readVideoStatus } from './video-status'

const state = ref(null)
const failed = ref(false)
let timer
let loading = false
let stopped = false

async function refresh() {
  clearTimeout(timer)
  if (loading || document.hidden || stopped) return
  loading = true
  try {
    state.value = await readVideoStatus()
    failed.value = false
  } catch {
    state.value = null
    failed.value = true
  } finally {
    loading = false
    if (!stopped && !document.hidden) timer = setTimeout(refresh, 3000)
  }
}

onMounted(() => {
  document.addEventListener('visibilitychange', refresh)
  refresh()
})
onUnmounted(() => {
  stopped = true
  clearTimeout(timer)
  document.removeEventListener('visibilitychange', refresh)
})
</script>

<template>
  <section id="video-status" class="card p-2 my-4" aria-labelledby="video-title">
    <div class="card-body">
      <div class="d-flex align-items-center justify-content-between flex-wrap mb-3 gap-2">
        <h2 id="video-title" class="h4 mb-0">{{ $t('video_status.title') }}</h2>
        <span v-if="state" class="badge" :class="state.encoder ? 'text-bg-success' : 'text-bg-secondary'" role="status">
          {{ $t(state.encoder ? 'video_status.streaming' : 'video_status.idle') }}
        </span>
      </div>
      <p v-if="failed" class="mb-0 text-body-secondary" role="status">{{ $t('video_status.read_failed') }}</p>
      <template v-if="state">
        <dl class="row mb-0 text-break">
          <dt class="col-md-4">{{ $t('video_status.driver') }}</dt>
          <dd class="col-md-8">{{ state.driver }} {{ $t(driverMessage(state.driverStatus)) }}</dd>
          <template v-if="state.renderGpu">
            <dt class="col-md-4">{{ $t('video_status.render_gpu') }}</dt>
            <dd class="col-md-8">{{ state.renderGpu }}</dd>
          </template>
          <template v-if="state.virtualDisplay">
            <dt class="col-md-4">{{ $t('video_status.virtual_display') }}</dt>
            <dd class="col-md-8">{{ state.virtualDisplay }}</dd>
          </template>
          <template v-if="state.encoder">
            <dt class="col-md-4">{{ $t('video_status.capture_gpu') }}</dt>
            <dd class="col-md-8">{{ state.captureGpu }} · {{ state.captureDisplay }}</dd>
            <dt class="col-md-4">{{ $t('video_status.encoder') }}</dt>
            <dd class="col-md-8">{{ state.encoder }} · {{ state.codec }}</dd>
            <dt class="col-md-4">{{ $t('video_status.encoder_latency') }}</dt>
            <dd class="col-md-8">
              <template v-if="state.encoderSamples">
                {{ state.encoderLatencyP95Ms.toFixed(2) }} ms · {{ $t('video_status.samples', { count: state.encoderSamples }) }}
              </template>
              <template v-else>{{ $t('video_status.waiting') }}</template>
            </dd>
            <template v-if="state.encoderSamples">
              <dt class="col-md-4">{{ $t('video_status.encoded_fps') }}</dt>
              <dd class="col-md-8">{{ state.encodedFps.toFixed(1) }} fps</dd>
            </template>
          </template>
          <template v-else-if="state.probeEncoder">
            <dt class="col-md-4">{{ $t('video_status.probe_encoder') }}</dt>
            <dd class="col-md-8">{{ state.probeEncoder }}</dd>
          </template>
        </dl>
        <div v-if="state.diagnostic" class="alert alert-warning mt-2 mb-0" role="status">
          {{ $t('video_status.' + state.diagnostic) }}
          <a href="./troubleshooting#logs" class="alert-link">{{ $t('video_status.logs') }}</a>
        </div>
      </template>
    </div>
  </section>
</template>
