# Desktop build of the firmware DSP chain. From firmware/: nix develop --command make -C harness
TP      = ../third_party
CMSIS   = $(TP)/CMSIS-DSP
CXX    ?= g++
CC     ?= gcc
FLAGS   = -O2 -g -D__GNUC_PYTHON__ -I../dsp -I$(CMSIS)/Include -I$(CMSIS)/PrivateInclude -I$(TP)/DaisySP/Source -I$(TP)/DaisySP/Source/Utility
CMSIS_SRC = $(addprefix $(CMSIS)/Source/FilteringFunctions/, arm_fir_interpolate_f32.c arm_fir_interpolate_init_f32.c \
            arm_fir_decimate_f32.c arm_fir_decimate_init_f32.c arm_biquad_cascade_df2T_f32.c arm_biquad_cascade_df2T_init_f32.c)
OBJ = build/main.o build/os_dsp.o build/fx_host_builtin.o build/nam_a2.o build/ir_conv.o build/nam_light.o build/dcblock.o $(patsubst $(CMSIS)/Source/FilteringFunctions/%.c,build/%.o,$(CMSIS_SRC))

all: build/harness build/mathtest build/ui_preview build/nam_run build/ir_check build/light_run build/light_check build/chain_check build/od_check build/eq_check build/fx_check build/tuner_check build/cab_check build/looper_check build/drums_check build/sdk_check
build/looper_check: looper_check.c ../dsp/looper.c ../dsp/looper.h
	@mkdir -p build
	$(CC) -O2 -g -Wall -Wextra -Werror -I../dsp looper_check.c ../dsp/looper.c -lm -o $@
build/drums_check: drums_check.c ../dsp/drums.c ../dsp/drums.h
	@mkdir -p build
	$(CC) -O2 -g -Wall -Wextra -Werror -I../dsp drums_check.c ../dsp/drums.c -lm -o $@
build/ir_check: ir_check.cpp ../dsp/ir_conv.cpp ../dsp/ir_conv.h ../dsp/pconv.h
	@mkdir -p build
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -I../dsp ir_check.cpp ../dsp/ir_conv.cpp -o $@
build/light_run: light_run.cpp ../dsp/nam_light.cpp ../dsp/nam_light.h ../dsp/nam_a2.cpp ../dsp/ir_conv.cpp ../dsp/pconv.h
	@mkdir -p build
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -I../dsp light_run.cpp ../dsp/nam_light.cpp ../dsp/nam_a2.cpp ../dsp/ir_conv.cpp -o $@
build/nam_run: nam_run.cpp ../dsp/nam_a2.cpp ../dsp/nam_a2.h
	@mkdir -p build
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -I../dsp nam_run.cpp ../dsp/nam_a2.cpp -o $@
build/ui_preview: ui_preview.c ../ui/ui.c ../ui/tuner_ui.c ../ui/ui.h ../drivers/lcd.h ../drivers/lcd_text.c ../drivers/font_data.h ../apps/v7-ui/blocks.h ../dsp/eq_design.h ../dsp/os_math.h ../dsp/drums.c ../dsp/drums.h
	@mkdir -p build
	$(CC) -O1 -g -Wall -Wextra -I../ui -I../drivers -I../include -I../dsp ui_preview.c ../ui/ui.c ../ui/tuner_ui.c ../drivers/lcd_text.c ../dsp/drums.c -lm -o $@
build/mathtest: mathtest.cpp ../dsp/os_math.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 $< -o $@
build/chain_check: chain_check.cpp $(filter-out build/main.o,$(OBJ))
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra $^ -lm -o $@
build/light_check: light_check.cpp $(filter-out build/main.o,$(OBJ))
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra $^ -lm -o $@
build/tuner_check: tuner_check.cpp ../dsp/tuner.cpp ../dsp/tuner.h ../dsp/os_math.h
	@mkdir -p build
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -Werror -I../dsp tuner_check.cpp ../dsp/tuner.cpp -o $@
build/cab_check: cab_check.cpp $(filter-out build/main.o,$(OBJ))
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra $^ -lm -o $@
build/fx_check: fx_check.cpp fx_v33.h ../dsp/fx_types.h ../dsp/os_fx.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra fx_check.cpp -lm -o $@
build/eq_check: eq_check.cpp ../dsp/eq_design.h ../dsp/os_math.h ../dsp/os_fx.h $(filter-out build/main.o,$(OBJ))
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra $(filter-out %.h,$^) -lm -o $@
build/od_check: od_check.cpp ../dsp/od_fx.h $(filter-out build/main.o,$(OBJ))
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra $(filter-out %.h,$^) -lm -o $@
build/sdk_check: sdk_check.cpp $(wildcard ../sdk/os/*.h ../sdk/effects/*.h) ../dsp/fx_types.h ../dsp/od_fx.h $(filter build/arm_%,$(OBJ))
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra -Werror $(filter-out %.h,$^) -lm -o $@
build/harness: $(OBJ)
	$(CXX) $^ -lm -o $@
build/main.o: main.cpp ../dsp/os_dsp.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -c $< -o $@
build/ir_conv.o: ../dsp/ir_conv.cpp ../dsp/ir_conv.h ../dsp/pconv.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -c $< -o $@
build/nam_light.o: ../dsp/nam_light.cpp ../dsp/nam_light.h ../dsp/pconv.h ../dsp/nam_a2.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -c $< -o $@
build/nam_a2.o: ../dsp/nam_a2.cpp ../dsp/nam_a2.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -c $< -o $@
build/os_dsp.o: ../dsp/os_dsp.cpp ../dsp/os_dsp.h ../dsp/os4_fir.h ../dsp/os_math.h ../dsp/nam_a2.h ../dsp/nam_light.h ../dsp/ir_conv.h ../dsp/os_fx.h ../dsp/od_fx.h ../dsp/eq_design.h ../dsp/fx_types.h ../dsp/fx_engine.h ../dsp/fx_host.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -c $< -o $@
build/fx_host_builtin.o: ../dsp/fx_host_builtin.cpp ../dsp/fx_host.h ../dsp/fx_engine.h ../dsp/fx_types.h ../dsp/od_fx.h ../dsp/os4_fir.h
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -Wall -Wextra -c $< -o $@
build/dcblock.o: $(TP)/DaisySP/Source/Utility/dcblock.cpp
	@mkdir -p build
	$(CXX) $(FLAGS) -std=c++17 -c $< -o $@
build/%.o: $(CMSIS)/Source/FilteringFunctions/%.c
	@mkdir -p build
	$(CC) $(FLAGS) -c $< -o $@
clean:
	rm -rf build
