all:
	west build -b promicro_nrf52840/nrf52840/uf2 . -- -DCMAKE_EXPORT_COMPILE_COMMANDS=On
	./build.sh
	pio run -e native
	./wa/build.sh
	pio run -e esp32c3 -j3
