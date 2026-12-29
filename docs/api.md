# API

Soltstlan's management API uses an HTTPS session cookie. Unless otherwise specified, sign in before making API calls. Send JSON requests with `Content-Type: application/json`.

The examples assume a verified HTTPS connection and an authenticated client. Use a protected cookie jar (`$cookie_jar`) with cURL, a `requests.Session` called `session` in Python or a web session called `$session` in PowerShell. The JavaScript examples run in the management page.

@htmlonly
<script src="api.js"></script>
@endhtmlonly

## POST /api/login

Send the administrator `username` and `password` as a JSON object. On success, keep the returned `soltstlan_session` cookie in the client's cookie jar. A successful login replaces the previous administrator session. Treat the cookie as a credential.

## POST /api/logout

Send an empty JSON object with the current session. A successful request returns HTTP 204, revokes the session on the host and expires the browser cookie. An expired or invalid session returns HTTP 401.

## GET /api/apps
@copydoc confighttp::getApps()

## POST /api/apps
@copydoc confighttp::saveApp()

## POST /api/apps/close
@copydoc confighttp::closeApp()

## DELETE /api/apps/{index}
@copydoc confighttp::deleteApp()

## GET /api/clients/list
@copydoc confighttp::getClients()

## POST /api/clients/unpair
@copydoc confighttp::unpair()

## POST /api/clients/unpair-all
@copydoc confighttp::unpairAll()

## GET /api/config
@copydoc confighttp::getConfig()

## GET /api/configLocale
@copydoc confighttp::getLocale()

## POST /api/config
@copydoc confighttp::saveConfig()

## POST /api/covers/upload
@copydoc confighttp::uploadCover()

## GET /api/logs
@copydoc confighttp::getLogs()

## POST /api/password
@copydoc confighttp::savePassword()

## POST /api/pin
@copydoc confighttp::savePin()

## POST /api/reset-display-device-persistence
@copydoc confighttp::resetDisplayDevicePersistence()

## POST /api/restart
@copydoc confighttp::restart()

<div class="section_buttons">

| Previous                                    |                                  Next |
|:--------------------------------------------|--------------------------------------:|
| [Performance Tuning](performance_tuning.md) | [Troubleshooting](troubleshooting.md) |

</div>

<details style="display: none;">
  <summary></summary>
  [TOC]
</details>
