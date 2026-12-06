# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
#
# Host tests of the node's logic, with the address and undefined
# behaviour sanitizers. Run from the top directory:
#
#   make -C tests

CC ?= cc
CFLAGS ?= -std=c11 -O1 -g -Wall -Wextra -Werror \
	-fsanitize=address,undefined -fno-sanitize-recover=all
CPPFLAGS += -I../src
OUT = build

TESTS = $(OUT)/test_node $(OUT)/test_grid

.PHONY: check clean
check: $(TESTS)
	@for t in $(TESTS); do echo "== $$t"; ./$$t || exit 1; done

$(OUT)/test_node: test_node.c ../src/node.c ../src/node.h ../src/frames.h t.h
	@mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ test_node.c ../src/node.c -lm

$(OUT)/test_grid: test_grid.c ../src/grid.c ../src/grid.h t.h
	@mkdir -p $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ test_grid.c ../src/grid.c

clean:
	rm -rf $(OUT)
