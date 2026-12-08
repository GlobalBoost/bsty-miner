#!/bin/sh
# verify_chain.sh - check bsty-miner's PoW hash against real GlobalBoost-Y
# blocks served by your own node (globalboost-cli).
#
# For every selected block, the raw 80-byte header is fetched with
# "getblockheader <hash> false", hashed by bsty-miner, and compared with the
# target encoded in that header's nBits. Every block on the chain was
# accepted by the wallet's consensus code, so a correct miner must report OK
# for all of them; a wrong hash would fail almost every block.
#
# Usage: scripts/verify_chain.sh [RECENT_COUNT] [SPREAD_COUNT]
#   RECENT_COUNT  most recent blocks to check (default 200)
#   SPREAD_COUNT  extra blocks spread evenly over the whole chain (default 100)
# Environment:
#   CLI    node CLI command (default: globalboost-cli), e.g.
#          CLI="globalboost-cli -datadir=/data/bsty"
#   MINER  path to bsty-miner (default: ./bsty-miner)
set -e
RECENT=${1:-200}
SPREAD=${2:-100}
CLI=${CLI:-globalboost-cli}
MINER=${MINER:-./bsty-miner}

tip=$($CLI getblockcount)
echo "Chain tip: $tip. Checking $RECENT recent blocks and $SPREAD spread over the chain."

{
	# genesis and evenly spread heights
	i=0
	while [ $i -le "$SPREAD" ]; do
		echo $(( tip * i / (SPREAD > 0 ? SPREAD : 1) ))
		i=$((i + 1))
	done
	# most recent blocks
	h=$((tip - RECENT + 1))
	[ $h -lt 0 ] && h=0
	while [ $h -le "$tip" ]; do
		echo $h
		h=$((h + 1))
	done
} | sort -n | uniq | while read -r height; do
	$CLI getblockheader "$($CLI getblockhash "$height")" false
done | $MINER --check-header -
