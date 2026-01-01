#!/bin/bash

gcc -Wall -Wextra -Werror src/main_pthread.c src/networkzeug.c -o build/ohio.o && \
./build/ohio.o data/hosts.txt data/rfc792.txt test/output.txt