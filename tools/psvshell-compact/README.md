# Original PSVshell compact HUD patch

This build patches Electry/PSVshell at commit 9a47b0eb22c60bdbddd8c7b5c9f1218c7e8a3037 and compiles the original module named PSVshell.skprx. No new kernel plugin or VitaShell runtime changes. Existing clock control and profiles remain. Upstream author credits and font license are preserved in the original source checkout.

SELECT + UP from hidden opens the compact OSD; SELECT + DOWN from OSD hides it. The original full clock menu and FPS-only mode remain reachable. The HUD contains aggregate CPU, GPU clock, process RAM/CDRAM budgets, FPS and frametime history, with no title, pagefile or individual cores. GPU use shows N/A until an independently verified real counter backend is available. Experimental, not hardware tested. Back up your existing plugin before replacing it; never load two copies simultaneously. Original supported firmware 3.60/3.65 only.
