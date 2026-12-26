CHECKS += check-wifi-waits
#| no page asks Wi-Fi's state with a call that is waited for (`wifi_status`; `wifi_look` has it), but
#| for the few that wait anyhow (their own list in the tool), and `src/hotspot.c` has no wait left in its end

check-wifi-waits:
	@python3 -I tools/wifiwaits-check.py
