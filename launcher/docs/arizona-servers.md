# Arizona RP server data

Verified on 18 November 2026.

## Server list and player counts

An unauthenticated `GET` returns a JSON object keyed by project. The response contained 33 entries in `arizona` and one entry in `vc` for Vice City. The installed Arizona Games Launcher v0.0.144 includes the API host and `launcher/servers` route in the shipped renderer bundle at `resources/app.asar` → `static/app/bundle.js`. The API returned `Access-Control-Allow-Origin: *` on the verified request. [Arizona Games server feed](https://api.arizona-five.com/launcher/servers)

| Field | Type | Meaning |
| --- | --- | --- |
| `number` | integer | Server number within the project |
| `name` | string | Display name |
| `ip` | string | Game address as a DNS name or IPv4 address |
| `port` | integer | Game port |
| `online` | integer | Current player count reported by Arizona Games |
| `maxplayers` | integer | Player capacity |
| `queue` | integer | Queue length |

The installed renderer reads the player counts directly from the response. Sort each project by `number` for the conventional server order. Both Arizona RP and Vice City have a server numbered `1`, so Orvex keys rows by address and port. Both arrays include `password` and may include other display metadata. The payload has no ping field. [Arizona Games server feed](https://api.arizona-five.com/launcher/servers)

## HTTP-проверка перед запуском

После нажатия «Играть» и успешной проверки установки лаунчер отправляет HTTP GET на `/` выбранного хоста по портам `80` и `825`. Например, для Mesa это `http://mesa.arizona-rp.com/` и `http://mesa.arizona-rp.com:825/`. Лаунчер читает заголовки первого ответа, записывает HTTP-статус и время ответа либо код сетевой ошибки в `launcher.log`, затем продолжает запуск. Для каждой стадии запроса в WinHTTP задан тайм-аут 1000 мс. Игровой пинг в списке серверов измеряется по UDP.

## Game latency

The official launcher's shipped `build/main.js` includes an ICMP probe backed by Windows `ping.exe`. The observed call checks whether fallback candidate addresses respond when the primary IPv4 lookup fails. It does not establish that the server list measures game-server RTT per row.

The public SA:MP query protocol uses UDP. Query `p` echoes four bytes and allows the process issuing the query to measure game-server round-trip time. Query `i` supplies server information including player count and capacity. In a Windows launcher, run the UDP query in the native host so the result measures the user's connection. [open.mp SA:MP query protocol](https://open.mp/docs/tutorials/QueryMechanism)

A verification query to `mesa.arizona-rp.com:7777` returned its live hostname and `713 / 1000` players with `i`, then echoed `p` in 60 ms. Both queries timed out on the Phoenix, Tucson and Page addresses from the same workstation. A timeout represents unavailable latency data and the launcher can continue displaying the player counts from the HTTPS feed. [Arizona Games server feed](https://api.arizona-five.com/launcher/servers) · [open.mp server query setting](https://open.mp/docs/server/config.json#query-server-information)
