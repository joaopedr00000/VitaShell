# Cangaco Cleaner B001

Standalone native experimental app, Title ID CGCL00001. No VitaShell runtime modifications, database rebuild, kernel plugin, or global RAM purge. Read-only inventory of accessible ux0, uma0, imc0, ur0; protected OS mounts excluded. No automatic deletion; select and confirm L+R+X. Close other apps, cancel downloads via LiveArea/PKGj before cleaning.

- Crash dumps at least one hour old, old logs at least seven days old under data or recognized crash files at partition root.
- Limited image/temp/cache/HTML suffixes in data cache directories and PKGj covers/cache, at least seven days old; manual selection.
- Old tasks (48 hours or more) under ux0:bgdl/t/<8 hex digits> and ux0:pkgj/<TITLEID>. Age is not proof of failed download; only manually mark canceled tasks. No deletion in bgdl/w or arbitrary PKG archives. Revalidate task tree and every file before deleting. Empty directories pruned. Concurrent app writes cannot be fully excluded: close apps and cancel downloads first. No database/queue API calls.
- Reports free app RAM/VRAM; releases own buffers at exit. No forced memory purge of other apps.
- 8192 candidates, 32 levels, path max 511 bytes; access errors and limits displayed. No network.
- X mark; Square bulk mark dumps/logs; L/R filter; D-pad navigate; Triangle review; Start scan; Circle exit. L+R+X confirms deletion.
- No hardware/Vita3K validation yet. UI uses pinned VitaSDK samples debugScreen. Not a public release.
