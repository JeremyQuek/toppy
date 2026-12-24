build:
	gcc main.c sysinfo.c -o out/toppy -framework IOKit -framework CoreFoundation

run: build
	sudo ./out/toppy

install: build
	@test -d /usr/local/bin || sudo install -d -o root -g wheel -m 755 /usr/local/bin
	sudo install -o root -g wheel -m 4755 out/toppy /usr/local/bin/toppy

uninstall:
	sudo rm -f /usr/local/bin/toppy
