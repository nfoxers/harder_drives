#!/bin/bash

gcc -Wall -Wextra -Werror src/main_pthread.c src/networkzeug.c src/threadzeug.c -o build/ohio.o && \
./build/ohio.o data/hosts.txt ok.raw output.raw