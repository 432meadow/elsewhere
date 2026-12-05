# elsewhere firmware — desktop build. (the Daisy build is daisy/Makefile.)
#
#   make gen     regenerate core/gen/* from ../../index.html (voices + tables; the grid only if missing)
#   make grid    regenerate the 0.5 degree site grid too (about five minutes)
#   make         build build/elsewhere (the WAV renderer) and build/voicetest
#   make check   the knob handling; the stress run (every place, clock wrap, random knobs, low memory);
#                then every species, C++ against the site's own JavaScript, twice: with libm, and with
#                the single-precision maths the Daisy build uses
#   make wavs    render the contrasting scenes into build/wav/ and print their measurements
CXX      ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wno-unused
B        := build
CORE     := core/rt.h core/engine.h core/natives.inc core/gen/voices.inc core/gen/tables.inc core/gen/grid.inc

all: $(B)/elsewhere $(B)/voicetest $(B)/knobtest $(B)/stress

$(B)/voices.o: core/voices.cpp $(CORE) | $(B)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(B)/engine.o: core/engine.cpp $(CORE) | $(B)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(B)/elsewhere: host/main.cpp $(B)/engine.o $(B)/voices.o daisy/speaker.h
	$(CXX) $(CXXFLAGS) host/main.cpp $(B)/engine.o $(B)/voices.o -o $@
$(B)/voicetest: host/voicetest.cpp $(B)/voices.o
	$(CXX) $(CXXFLAGS) $^ -o $@
# the same voices with the Daisy build's single-precision maths (ELS_FASTMATH), so that path is tested too
$(B)/voices-fast.o: core/voices.cpp $(CORE) | $(B)
	$(CXX) $(CXXFLAGS) -DELS_FASTMATH -c $< -o $@
$(B)/voicetest-fast: host/voicetest.cpp $(B)/voices-fast.o
	$(CXX) $(CXXFLAGS) -DELS_FASTMATH $^ -o $@
$(B)/stress: host/stress.cpp $(B)/engine.o $(B)/voices.o
	$(CXX) $(CXXFLAGS) $^ -o $@
$(B)/knobtest: host/knobtest.cpp daisy/knobs.h core/engine.h | $(B)
	$(CXX) $(CXXFLAGS) $< -o $@
$(B):
	mkdir -p $(B)

tools/node_modules:
	cd tools && npm install
gen: tools/node_modules
	cd tools && node extract.js
grid: tools/node_modules
	cd tools && node extract.js --grid --deg 0.5

check: $(B)/voicetest $(B)/voicetest-fast $(B)/knobtest $(B)/stress tools/node_modules
	$(B)/knobtest
	$(B)/stress
	$(B)/voicetest > $(B)/cpp.txt
	cd tools && node reference.js > ../$(B)/js.txt
	cd tools && node compare.js ../$(B)/cpp.txt ../$(B)/js.txt
	$(B)/voicetest-fast > $(B)/cpp-fast.txt
	cd tools && node compare.js ../$(B)/cpp-fast.txt ../$(B)/js.txt --fast

R := $(B)/elsewhere --seconds 90
wavs: $(B)/elsewhere
	mkdir -p $(B)/wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2  --out $(B)/wav/vermont-june-dawn.wav
	$(R) --lat 44.0  --lon -72.5  --doy 20  --time 13   --out $(B)/wav/vermont-january-noon.wav
	$(R) --lat -3.0  --lon -60.0  --doy 100 --time 23   --out $(B)/wav/amazon-night.wav
	$(R) --lat 23.0  --lon 10.0   --doy 200 --time 12   --out $(B)/wav/sahara-noon.wav
	$(R) --lat -77.5 --lon 166.0  --doy 355 --time 12   --out $(B)/wav/ross-island-midsummer.wav
	$(R) --lat 30.0  --lon -40.0  --doy 180 --time 15   --out $(B)/wav/open-atlantic.wav
	$(R) --lat 35.7  --lon 139.5  --doy 200 --time 19   --out $(B)/wav/tokyo-july-dusk.wav
	$(R) --lat 36.1  --lon -112.1 --doy 130 --time 6    --out $(B)/wav/grand-canyon-may-morning.wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2 --density 0.05 --out $(B)/wav/vermont-june-dawn-thin.wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2 --density 1    --out $(B)/wav/vermont-june-dawn-full.wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2 --dub 1        --out $(B)/wav/vermont-june-dawn-dub.wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2 --density 1 --speaker 1 --out $(B)/wav/vermont-june-dawn-full-speaker.wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2 --dub 1 --speaker 1     --out $(B)/wav/vermont-june-dawn-dub-speaker.wav
	$(R) --lat 44.0  --lon -72.5  --doy 160 --time 5.2 --density 1 --unplug 5  --out $(B)/wav/vermont-june-dawn-unplugging.wav

clean:
	rm -rf $(B)
.PHONY: all gen grid check wavs clean
