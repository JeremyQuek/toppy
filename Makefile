build:
	gcc main.c sysinfo.c -o out/toppy

run: build
	sudo ./out/toppy

install: build
	sudo install -o root -g wheel -m 4755 out/toppy /usr/local/bin/toppy

uninstall:
	sudo rm -f /usr/local/bin/toppy
