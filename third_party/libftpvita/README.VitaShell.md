# FTP transfer indicator

The vendored MIT-licensed libftpvita from xerpi (commit 77a1d39c1d6f11a55fe65a6ed9fe707bff5ede4b) measures only successful file-data socket operations (STOR/APPE/RETR), not FTP control traffic, directory listings or other network activity. Aggregate counters are atomic 32-bit unsigned values; sampling handles wrap modulo 2^32. The existing FTP icon, date/time and battery remain; two small lines beside the icon show receive (green) and send (blue) in decimal KB/s or MB/s, updated every 500 ms while FTP is active. No separate plugin. No persistent telemetry.
