#!/bin/sh
# Captive-portal probe for the pen browser.
#
# Prints the portal URL when the current Wi-Fi network wants a browser login,
# prints nothing (exit 1) when the network is already usable.
#
# Called by libpenfilechooser.so when a page load fails, and can be run by
# hand:  sh /userdisk/pen-netcheck.sh

LIMIT=6
UA="Mozilla/5.0 (X11; Linux aarch64) PenPortal/1.0"
HDR=/tmp/.pen-netcheck.hdr
BODY=/tmp/.pen-netcheck.body

cleanup() {
    rm -f "$HDR" "$BODY"
}
trap cleanup EXIT

# Absolute-ize a Location header value.
abs_url() {
    loc="$1"
    base="$2"
    case "$loc" in
        http://*|https://*) printf '%s\n' "$loc" ;;
        //*) printf 'http:%s\n' "$loc" ;;
        /*) printf '%s%s\n' "$(printf '%s' "$base" | sed 's#^\(https\?://[^/]*\).*#\1#')" "$loc" ;;
        *) printf '%s/%s\n' "$(printf '%s' "$base" | sed 's#^\(https\?://[^/]*\).*#\1#')" "$loc" ;;
    esac
}

# Returns 0 and prints the URL when a portal is detected,
#         2 when the network looks online,
#         1 when the result is inconclusive.
probe() {
    url="$1"
    expect="$2"

    rm -f "$HDR" "$BODY"
    code=$(curl -sS -m "$LIMIT" -A "$UA" -D "$HDR" -o "$BODY" \
                -w '%{http_code}' "$url" 2>/dev/null)
    [ -n "$code" ] || return 1

    loc=$(tr -d '\r' < "$HDR" 2>/dev/null |
          awk 'tolower($1) == "location:" { print $2; exit }')
    if [ -n "$loc" ]; then
        abs_url "$loc" "$url"
        return 0
    fi

    [ "$code" = "$expect" ] && return 2

    # A login page served with 200 instead of the expected 204.
    if [ "$code" = "200" ]; then
        loc=$(grep -oiE "(location\.href|window\.location)[[:space:]]*=[[:space:]]*['\"][^'\"]+" "$BODY" 2>/dev/null |
              head -1 | sed "s/.*['\"]//")
        [ -n "$loc" ] && { abs_url "$loc" "$url"; return 0; }
        loc=$(grep -oiE '<meta[^>]+http-equiv=["'"'"']*refresh[^>]*>' "$BODY" 2>/dev/null |
              head -1 | sed -n "s/.*url=\([^\"'> ]*\).*/\1/ip")
        [ -n "$loc" ] && { abs_url "$loc" "$url"; return 0; }
    fi

    return 1
}

# 1) China-friendly 204 endpoints.
probe "http://connect.rom.miui.com/generate_204" 204
rc=$?
[ "$rc" -eq 0 ] && exit 0
[ "$rc" -eq 2 ] && exit 1

# 2) A plain 200 page: any real answer means the network is passable.
probe "http://www.baidu.com/" 200
rc=$?
[ "$rc" -eq 0 ] && exit 0
[ "$rc" -eq 2 ] && exit 1

# 3) Generic fallback.
probe "http://connectivitycheck.gstatic.com/generate_204" 204
rc=$?
[ "$rc" -eq 0 ] && exit 0
[ "$rc" -eq 2 ] && exit 1

# 4) The gateway itself often serves (or redirects to) the login page, which
#    still works when DNS/internet is blocked before authentication.
gw=$(ip route 2>/dev/null | awk '/^default /{for(i=1;i<=NF;i++)if($i=="via")print $(i+1);exit}')
[ -z "$gw" ] && gw=$(route -n 2>/dev/null | awk '$1=="0.0.0.0" && $2!="0.0.0.0"{print $2;exit}')
if [ -n "$gw" ]; then
    probe "http://$gw/" 200
    rc=$?
    [ "$rc" -eq 0 ] && exit 0
fi

exit 1
