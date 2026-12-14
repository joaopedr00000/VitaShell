# Cangaco Cleaner B004

Standalone native experimental app, Title ID CGCL00001. No VitaShell runtime modifications, database rebuild, kernel plugin, or global RAM purge. Read-only inventory of accessible ux0, uma0, imc0, ur0; protected OS mounts excluded. No automatic deletion; select and confirm L+R+X. Close other apps, cancel downloads via LiveArea/PKGj before cleaning.

- Crash dumps at least one hour old, old logs at least seven days old under data or recognized crash files at partition root.
- Limited image/temp/cache/HTML suffixes in data cache directories and PKGj covers/cache, at least seven days old; manual selection.
- Old tasks (48 hours or more) under ux0:bgdl/t/<8 hex digits> and ux0:pkgj/<TITLEID>. Age is not proof of failed download; only manually mark canceled tasks. No deletion in bgdl/w or arbitrary PKG archives. Revalidate task tree and every file before deleting. Empty directories pruned. Concurrent app writes cannot be fully excluded: close apps and cancel downloads first. No database/queue API calls.
- Reports free app RAM/VRAM; releases own buffers at exit. No forced memory purge of other apps.
- 8192 candidates, 32 levels, path max 511 bytes; access errors and limits displayed. No network.
- X mark; Square bulk mark dumps/logs; L/R filter; D-pad navigate; Triangle review; Start scan; Circle exit. L+R+X confirms deletion.
- No hardware/Vita3K validation yet. UI uses a native double-buffered 960x544 pixel renderer and pinned VitaSDK sample font. Not a public release.

## App manager (SELECT)
- List native applications in ux0:app with validated param.sfo TITLE_ID and title. No uninstall of system NPXS IDs, Cleaner, VitaShell or molecularShell.
- Uninstall through ScePromoterUtilityDeletePkg (same system service used by VitaShell), never manually delete app directory or rebuild app.db. System uninstallation may remove associated saves, DLC and patches; explicit confirmation, user must close app and back up.
- Separate data reset for exact nine-character uppercase alphanumeric Title ID directories under data on ux0/uma0/imc0/ur0. Preview file count/size, compare two tree snapshots, remove only matching files after explicit L+R+X. Saves inside the selected data folder can be lost; native user/savedata folders are untouched by this operation. Empty nested directories may remain.
- Possible orphan detection compares mounted app roots and Promoter existence; missing/ambiguous query results are not proof of absence. Unknown custom-name folders are not guessed or removed. No automatic bulk deletion.
- No hardware test yet. Native package service may reject actions on unsupported firmware.

## B003 graphics
Native graphical main menu with storage cards and progress bars, four navigation tiles, highlighted eight-row lists, colored category labels and confirmation panels. No vitaGL/vita2d dependency; two 2 MiB CDRAM buffers and SDK display API. Directional controls, X, Circle, L/R. No touch support in this build. Data deletion remains explicit; unknown custom folder names are not inferred. App manager filters start directly from each home tile. No physical or emulator validation yet.

## B004/B005 expanded review
Research: Vita Developer Wiki Files on the PS Vita; blastrock/pkgj README Q&A; theheroGAC PSV Cleaner feature documentation. Added manual archive and trash/temp categories; expanded cache and diagnostic log rules, including documented project paths for GreenVita, VitaPlus, TwitchOnVita. No generic deletion of DB, licenses, appmeta, plugins or system volumes. Age defaults unchanged. Logs/dumps bulk marking remains explicit. Archives, trash/temp and caches require manual selection. Never clean while downloads/installations run.
All direct child folders in data on accessible volumes are now considered, except protected names. Custom names matched against installed titles/IDs and advisory family aliases. Unknown names are shown in residual-data view as REVISAR, not proven orphans. Folder byte estimates capped at 8192 files; partial sizes indicated. Known families and exact IDs not found are only candidates, never auto-deleted. No complete mapping is possible; data may be shared or useful for reinstall. Backup and confirm. Native package uninstall remains separate.
Refined dark-blue graphical theme with icons, accent bars and fixed list text alignment. No device validation. Sources: https://www.psdevwiki.com/vita/Files_on_the_PS_Vita ; https://github.com/blastrock/pkgj ; https://github.com/theheroGAC/PSV-Cleaner .

## B005 select all
Square toggles all files in the current filter, across every page, including manual-review types. Existing selection in other filters remains. Triangle opens confirmation; do not select unknown archives or active tasks. In the app data manager, Square toggles all data folders in the current filter; SELECT toggles a single folder, Triangle reviews selected folders with individual L+R+X confirmation. Installed app entries cannot be bulk-selected/uninstalled. No destructive action occurs when marking. Version 01.04.
