#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
UDP_LOG="${SCRIPT_DIR}/udp_responses.log"
SESSION="tpx4_ioc"

touch "${UDP_LOG}"

if ! command -v tmux >/dev/null 2>&1; then
    echo "tmux is not installed."
    echo "Use two terminals instead:"
    echo "  terminal 1: cd ${SCRIPT_DIR} && TPX4_UDP_RESPONSE_LOG=${UDP_LOG} TPX4_UDP_RESPONSE_STDOUT=0 ./st.cmd"
    echo "  terminal 2: tail -f ${UDP_LOG}"
    exit 1
fi

tmux kill-session -t "${SESSION}" >/dev/null 2>&1 || true
tmux new-session -d -s "${SESSION}" -c "${SCRIPT_DIR}" \
    "TPX4_UDP_RESPONSE_LOG='${UDP_LOG}' TPX4_UDP_RESPONSE_STDOUT=0 ./st.cmd"
tmux set-option -t "${SESSION}" prefix C-b
tmux set-option -t "${SESSION}" mouse on
tmux split-window -h -t "${SESSION}:0" -c "${SCRIPT_DIR}"
tmux send-keys -t "${SESSION}:0.1" "tail -n 200 -f '${UDP_LOG}'" C-m
tmux select-pane -t "${SESSION}:0.0" -T "IOC"
tmux select-pane -t "${SESSION}:0.1" -T "UDP responses"
tmux select-pane -t "${SESSION}:0.0"
tmux attach-session -t "${SESSION}"
