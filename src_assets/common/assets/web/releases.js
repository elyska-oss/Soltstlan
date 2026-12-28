import { gt, prerelease, valid } from 'semver'

const repository = 'elyska-oss/Soltstlan'
const api = `https://api.github.com/repos/${repository}/releases`
const releasePage = `https://github.com/${repository}/releases/tag/`

// Keep both the request and the download destination scoped to this fork.
function publishedRelease(release) {
  const tag = release?.tag_name
  return typeof tag === 'string' && valid(tag) &&
    release.draft === false && release.html_url === releasePage + tag &&
    release.prerelease === Boolean(prerelease(tag))
}

export async function checkUpdates(version, notifyPreReleases, request = fetch) {
  const previews = ['true', '1', 'enabled', 'enable', 'yes', 'on'].includes(String(notifyPreReleases).toLowerCase())
  if (!valid(version)) return { status: 'unavailable' }

  try {
    const response = await request(previews ? api + '?per_page=100' : api + '/latest', {
      redirect: 'error',
      credentials: 'omit',
      signal: AbortSignal.timeout(5000),
    })
    if (response.status === 404) return { status: 'no_release' }
    if (!response.ok) return { status: 'unavailable' }

    const data = await response.json()
    const releases = previews ? data : [data]
    if (!Array.isArray(releases)) return { status: 'unavailable' }

    let stable = null
    let preview = null
    for (const release of releases.filter(publishedRelease)) {
      if (release.prerelease) {
        if (previews && (!preview || gt(release.tag_name, preview.tag_name))) preview = release
      } else if (!stable || gt(release.tag_name, stable.tag_name)) {
        stable = release
      }
    }
    if (!stable && !preview) return { status: 'no_release' }

    const updates = []
    if (preview && gt(preview.tag_name, version) && (!stable || gt(preview.tag_name, stable.tag_name))) {
      updates.push(preview)
    }
    if (stable && gt(stable.tag_name, version)) updates.push(stable)
    return { status: updates.length ? 'available' : 'up_to_date', updates }
  } catch {
    // A LAN-only host may have no route to GitHub.
    return { status: 'unavailable' }
  }
}
