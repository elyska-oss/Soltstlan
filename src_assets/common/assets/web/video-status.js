const driverMessages = {
  '0': 'ready',
  '-1': 'unavailable',
  '-2': 'incompatible',
  '-3': 'watchdog_failed'
}

export function driverMessage(status) {
  return 'video_status.' + (driverMessages[status] ?? 'unknown')
}

export async function readVideoStatus(request = fetch) {
  const response = await request('./api/video-status', {
    cache: 'no-store',
    redirect: 'error',
    signal: AbortSignal.timeout(5000)
  })
  if (!response.ok) throw new Error('Video status unavailable')
  const data = await response.json()
  if (data.status !== true) throw new Error('Invalid video status')
  return data
}
