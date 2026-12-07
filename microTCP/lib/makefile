# Compatibility with the original build command from lib/.
.PHONY: all client server test clean run-client run-server
all client server:
	$(MAKE) -C .. all
test clean run-client run-server:
	$(MAKE) -C .. $@
