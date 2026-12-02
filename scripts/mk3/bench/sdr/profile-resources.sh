#!/bin/sh
# Sample global CPU/RAM and the named flight process under an independently applied test load.
set -eu
export LC_ALL=C

if [ "$#" -ne 3 ]; then
    echo "usage: sh $0 FLIGHT_PID INTERVAL_SECONDS SAMPLE_COUNT" >&2
    exit 2
fi
pid=$1
interval=$2
count=$3
for value in "$pid" "$interval" "$count"; do
    case "$value" in
        ''|0|0*|*[!0-9]*) echo 'Provide positive integers without leading zeros' >&2; exit 2 ;;
    esac
done

proc="/proc/$pid"
process_start() {
    awk 'sub(/^.*\) /, "") && NF >= 20 { print $20; found=1 } END { exit !found }' "$proc/stat"
}
start=$(process_start)
printf '# boot_id=%s kernel=%s pid=%s start_ticks=%s exe=%s interval_seconds=%s\n' \
    "$(cat /proc/sys/kernel/random/boot_id)" "$(uname -r)" "$pid" "$start" "$(readlink "$proc/exe")" "$interval"
printf '# cpu,uptime_s,name,total_ticks,idle_ticks,interval_idle_percent\n'
printf '# mem,uptime_s,total_kib,available_kib,available_percent,flight_rss_kib\n'

# Pass raw counters to a single collector so the previous CPU sample is retained.
collect() {
    sample=0
    while [ "$sample" -le "$count" ]; do
        [ "$(process_start)" = "$start" ] || return 1
        read -r uptime _ < /proc/uptime
        printf 'sample %s\n' "$uptime"
        awk '$1 ~ /^cpu[0-9]*$/ { print }' /proc/stat || return 1
        awk '/^(MemTotal|MemAvailable):/ { print }' /proc/meminfo || return 1
        awk '/^VmRSS:/ { print }' "$proc/status" || return 1
        [ "$(process_start)" = "$start" ] || return 1
        printf 'end\n'
        sample=$((sample + 1))
        if [ "$sample" -le "$count" ]; then sleep "$interval" || return 1; fi
    done
    printf 'complete\n'
}

collect | awk '
    $1 == "sample" { now=$2; mem_total=mem_available=rss=""; cpus=0 }
    $1 ~ /^cpu[0-9]*$/ {
        name=$1
        # The guest counters are already included in user and nice.
        total=$2+$3+$4+$5+$6+$7+$8+$9
        if (seen[name]) {
            elapsed=total-last_total[name]; idle=$5-last_idle[name]
            if (elapsed <= 0 || idle < 0 || idle > elapsed) invalid=1
            else printf "cpu,%s,%s,%.0f,%.0f,%.2f\n", now,name,total,$5,100*idle/elapsed
        } else if (samples > 0) invalid=1
        last_total[name]=total; last_idle[name]=$5; seen[name]=1; cpus++
    }
    $1 == "MemTotal:" { mem_total=$2 }
    $1 == "MemAvailable:" { mem_available=$2 }
    $1 == "VmRSS:" { rss=$2 }
    $1 == "end" {
        if (cpus == 0 || (samples > 0 && cpus != previous_cpus) ||
            mem_total <= 0 || mem_available == "" || mem_available > mem_total || rss == "") invalid=1
        else printf "mem,%s,%s,%s,%.2f,%s\n", now,mem_total,mem_available,100*mem_available/mem_total,rss
        previous_cpus=cpus; samples++
    }
    $1 == "complete" { complete=1 }
    END {
        if (!complete || invalid || samples < 2) {
            print "Resource capture incomplete or counters changed" > "/dev/stderr"
            exit 1
        }
    }
'
