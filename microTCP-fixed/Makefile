BUILD ?= build
.PHONY: all test clean run-server run-client
all:
	cmake -S . -B $(BUILD)
	cmake --build $(BUILD)
test: all
	ctest --test-dir $(BUILD) --output-on-failure
clean:
	cmake -E rm -rf $(BUILD)
run-server: all
	$(BUILD)/test/test_microtcp_server
run-client: all
	$(BUILD)/test/test_microtcp_client
