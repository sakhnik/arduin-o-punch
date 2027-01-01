#!/bin/bash -e

cd $(dirname "${BASH_SOURCE[0]}")

em++ \
    -std=gnu++17 \
    -lembind \
    aop.cpp ../lib/aop/aop/*.cpp \
    -o aop.js \
    -DBUILD_WA=1

    #-s SINGLE_FILE=1
