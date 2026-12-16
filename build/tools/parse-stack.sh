#!/bin/bash

addrs=$(echo $* | grep -oP 'ra \K0x[0-9a-f]+' | paste -sd ' ')

addr2line -e $1 $addrs
