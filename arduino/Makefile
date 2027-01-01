all:
	pio run -e promicro
	./build.sh
	pio run -e native
	./wa/build.sh
	pio run -e esp32c3 -j3
