#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

//SDL container ojbect
typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
} sdl_t;

//emulator configuration object
typedef struct {
    //SDL window dimensions
    uint32_t window_width;
    uint32_t window_height;

    //foreground/background colors RGBA8888
    uint32_t fg_color;
    uint32_t bg_color;

    //amount to scale a chip8 pixel by
    uint32_t scale_factor;

    //draw pixel outlines yes/no
    bool pixel_outlines;
} config_t;

//emulator states
typedef enum {
    QUIT,
    RUNNING,
    PAUSED,
} emulator_state_t;

//chip8 instruction format
typedef struct {
    uint16_t opcode;
    uint16_t NNN;       //12 bit address/constant
    uint8_t NN;         //8 bit constant
    uint8_t N;          //4 bit constant
    uint8_t X;          //4 bit register identifier
    uint8_t Y;          //4 bit register identifier
    
} instruction_t;

//chip8 machine object
typedef struct {
    emulator_state_t state;
    uint8_t ram[0x1000];    //4096 bytes of memory in the chip-8
    bool display[64*32];    //emulate original chip8 pixels
    uint16_t stack[16];     //subroutine stack
    uint8_t stack_depth;
    uint8_t V[16];          //data registers V0-VF
    uint16_t I;             //index register
    uint16_t PC;            //program counter
    uint8_t delay_timer;    //decrements at 60hz when >0
    uint8_t sound_timer;    //decrements at 60hz and will play a tone when >0
    bool keypad[16];        //hexadecimal keypad 0x0-0xF
    const char *rom_name;   //currently running ROM
    instruction_t inst;     //currently executing instruction
    uint8_t wait_register;
    bool waiting_for_key;
    bool draw_pending;
} chip8_t;

static const uint8_t keymap[16] = { SDLK_X, SDLK_1, SDLK_2, SDLK_3, SDLK_Q, SDLK_W, SDLK_E, SDLK_A, SDLK_S, SDLK_D, SDLK_Z, SDLK_C, SDLK_4, SDLK_R, SDLK_F, SDLK_V };

//initialize SDL
bool init_sdl(sdl_t *sdl, const config_t config) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("Could not initialize SDL: %s", SDL_GetError());
        return false;
    }

    sdl->window = SDL_CreateWindow("Chip-8 Emulator", config.window_width * config.scale_factor, config.window_height * config.scale_factor, 0);
    if (!sdl->window) {
        SDL_Log("Could not create SDL Window: %s", SDL_GetError());
        return false;
    }

    sdl->renderer = SDL_CreateRenderer(sdl->window, NULL);
    if (!sdl->renderer) {
        SDL_Log("Could not create SDL Renderer; %s", SDL_GetError());
        return false;
    }

    //initialized with no errors
    return true;
}

//setup initial emulator config from command line args
bool set_config_from_args(config_t *config, int argc, char **argv) {

    //set defaults
    *config = (config_t) {
        .window_width  = 64,
        .window_height = 32,
        .fg_color = 0xFFFFFFFF,
        .bg_color = 0x000000FF, 
        .scale_factor = 20,
        .pixel_outlines = false, 
    };

    //override defaults from passed in args
    for (int i = 1; i < argc; i++) {
        (void)argv[i];
    }

    return true;    //success
}

//initialize chip8 machine
bool init_chip8(chip8_t *chip8, const char rom_name[]) {
    const uint32_t entry_point = 0x200; //chip8 ROMs will be loaded to 0x200
    const uint8_t font[] = {
        0xF0, 0x90, 0x90, 0x90, 0xF0, // 0
        0x20, 0x60, 0x20, 0x20, 0x70, // 1
        0xF0, 0x10, 0xF0, 0x80, 0xF0, // 2
        0xF0, 0x10, 0xF0, 0x10, 0xF0, // 3
        0x90, 0x90, 0xF0, 0x10, 0x10, // 4
        0xF0, 0x80, 0xF0, 0x10, 0xF0, // 5
        0xF0, 0x80, 0xF0, 0x90, 0xF0, // 6
        0xF0, 0x10, 0x20, 0x40, 0x40, // 7
        0xF0, 0x90, 0xF0, 0x90, 0xF0, // 8
        0xF0, 0x90, 0xF0, 0x10, 0xF0, // 9
        0xF0, 0x90, 0xF0, 0x90, 0x90, // A
        0xE0, 0x90, 0xE0, 0x90, 0xE0, // B
        0xF0, 0x80, 0x80, 0x80, 0xF0, // C
        0xE0, 0x90, 0x90, 0x90, 0xE0, // D
        0xF0, 0x80, 0xF0, 0x80, 0xF0, // E
        0xF0, 0x80, 0xF0, 0x80, 0x80,  // F
    };
    //load font
    memcpy(&chip8->ram[0x50], font, sizeof(font));

    //open ROM file
    FILE *rom = fopen(rom_name, "rb");
    if (!rom) {
        SDL_Log("ROM file %s is invalid or does not exist\n", rom_name);
        return false;
    }

    //get/check ROM size
    if (fseek(rom, 0, SEEK_END) != 0) { fclose(rom); return false; }
    const long rom_length = ftell(rom);
    if (rom_length < 0) { fclose(rom); return false; }
    const size_t rom_size = (size_t)rom_length;
    const size_t max_size = sizeof chip8->ram - entry_point;
    rewind(rom);
    
    if (rom_size > max_size) {
        SDL_Log("ROM file %s is too big, ROM size: %llu, Max size allowed: %llu", rom_name, (unsigned long long)rom_size, (unsigned long long)max_size);
        fclose(rom);
        return false;
    }

    //load ROM
    if (fread(&chip8->ram[entry_point], rom_size, 1, rom) != 1) {
        SDL_Log("Could not read ROM file %s into chip8 memory", rom_name);
        return false;
    }

    fclose(rom);

    //set chip8 machine defaults
    chip8->state = RUNNING;     //default machine state to on/running
    chip8->PC = entry_point;    //start program counter at ROM entry point
    chip8->rom_name = rom_name;
    chip8->draw_pending = true;

    return true;    // success
}

//final cleanup
void final_cleanup(const sdl_t sdl) {
    //shuts down SDL
    SDL_DestroyRenderer(sdl.renderer);
    SDL_DestroyWindow(sdl.window);
    SDL_Quit();
}

//handle user input
void handle_input(chip8_t *chip8) {
    SDL_Event event;

    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_EVENT_QUIT:
                //exit window, quit program
                chip8->state = QUIT; // will exit emulator loop
                return;

            case SDL_EVENT_KEY_DOWN:
                switch (event.key.key) {
                    case SDLK_ESCAPE:
                        //escape key; exit window and end program
                        chip8->state = QUIT;
                        return;
                    case SDLK_SPACE:
                        //space bar, will pause the emulator
                        if (chip8->state == RUNNING) {
                            chip8->state = PAUSED;  //pause
                            printf("paused\n");
                        } else {
                            chip8->state = RUNNING; //resume
                            printf("resumed\n");
                        }
                        return;
                    default:
                        for (uint8_t k = 0; k < 16; ++k) if (event.key.key == keymap[k]) chip8->keypad[k] = true;
                        break;
                }
                break;
            case SDL_EVENT_KEY_UP:
                for (uint8_t k = 0; k < 16; ++k) if (event.key.key == keymap[k]) chip8->keypad[k] = false;
                break;
            default:
                break;
        }
    }
}

//clear screen / SDL window to background color
void clear_screen(const sdl_t sdl, const config_t config) {
    const uint8_t r = (config.bg_color >> 24) & 0xFF;
    const uint8_t g = (config.bg_color >> 16) & 0xFF;
    const uint8_t b = (config.bg_color >> 8) & 0xFF;
    const uint8_t a = (config.bg_color >> 0) & 0xFF;

    SDL_SetRenderDrawColor(sdl.renderer,r,g,b,a);
    SDL_RenderClear(sdl.renderer);
}

void update_screen(const sdl_t sdl,const config_t config, const chip8_t chip8) {
    SDL_FRect rect = {.x = 0, .y = 0, .w = config.scale_factor, .h = config.scale_factor};
    //grab colour values to draw
    
    const uint8_t bg_r = (config.bg_color >> 24) & 0xFF;
    const uint8_t bg_g = (config.bg_color >> 16) & 0xFF;
    const uint8_t bg_b = (config.bg_color >> 8) & 0xFF;
    const uint8_t bg_a = (config.bg_color >> 0) & 0xFF;

    const uint8_t fg_r = (config.fg_color >> 24) & 0xFF;
    const uint8_t fg_g = (config.fg_color >> 16) & 0xFF;
    const uint8_t fg_b = (config.fg_color >> 8) & 0xFF;
    const uint8_t fg_a = (config.fg_color >> 0) & 0xFF;

    //loop through display pixels, draw a rectangle per pixel to the SDL window
    for (uint32_t i = 0; i < 64u * 32u; i++) {
        //translate 1d i value into 2d x,y coordinates
        //x = i % window width
        //y = i / window width
        rect.x = (i % config.window_width) * config.scale_factor;
        rect.y = (i / config.window_width) * config.scale_factor;

        if (chip8.display[i]) {
            //pixel is on, draw fg color
            SDL_SetRenderDrawColor(sdl.renderer, fg_r, fg_g, fg_b, fg_a);
            SDL_RenderFillRect(sdl.renderer, &rect);

            if (config.pixel_outlines) {
                //if user wants drawing pixel outlines
                SDL_SetRenderDrawColor(sdl.renderer, bg_r, bg_g, bg_b, bg_a);
                SDL_RenderRect(sdl.renderer, &rect);
            }
        } else {
            //pixel is off, draw bg color
            SDL_SetRenderDrawColor(sdl.renderer, bg_r, bg_g, bg_b, bg_a);
            SDL_RenderFillRect(sdl.renderer, &rect);
        }
    }
    SDL_RenderPresent(sdl.renderer);
}

#ifdef DEBUG
    void print_debug_info(chip8_t *chip8) {
        printf("Address: 0x%04X, opcode: 0x%04X Desc: ", chip8->PC-2, chip8->inst.opcode);
        switch ((chip8->inst.opcode >> 12) & 0x0F) {
        case 0x00:
            if (chip8->inst.NN == 0xE0) {
                //0x00E0: clear the screen
                printf("clear screen\n");

            } else if (chip8->inst.NN == 0xEE) {
                //0x00EE: return from subroutine
                //set program counter to last address on the subroutine stack (pop)
                //so that the next opcode will be gotten from that adddress
                printf("return from subroutine\n");
            } else {
                printf("unimplemented opcode\n");
            }
            break;
        case 0x01:
            //0x1NNN: jumps to address NNN
            printf("jump to address NNN (0x%04X)\n", chip8->inst.NNN);
            break; 
        case 0x02:
            //0x2NNN: call subroutine at NNN
            //store current address to return to on subroutine stack (push)
            //and set program counter to subroutine address so that the next opcode
            //is gotten from there
            printf("call subroutine at 0x%03X\n", chip8->inst.NNN);
            break;
        case 0x03:
            //0x3XNN: check if Vx == NN, if so skip the next instruction
            printf("check if V%X (0x%02X) == NN (0x%02X), skip next instruction if true\n", 
                    chip8->inst.X, chip8->V[chip8->inst.X], chip8->inst.NN);     //skip next opcode/instruction
            break;
        case 0x04:
            //0x4XNN: check if Vx != NN, if so skip the next instruction
            printf("check if V%X (0x%02X) != NN (0x%02X), skip next instruction if true\n", 
                    chip8->inst.X, chip8->V[chip8->inst.X], chip8->inst.NN);     //skip next opcode/instruction
            break;
        case 0x06:
            //0x06XNN: set register Vx to NN
            printf("set register V%X = NN (0x%02X)\n", chip8->inst.X, chip8->inst.NN);
            break;
        case 0x07:
            //0x07XNN: add NN to Vx
            printf("set register V%X (0x%02X) += NN (0x%02X). Result: 0x%02X\n",chip8->inst.X,
                    chip8->V[chip8->inst.X] ,chip8->inst.NN, chip8->V[chip8->inst.X] + chip8->inst.NN);
            break;
        case 0x0A:
            //0xANNN: set index register I to NNN
            printf("set I to NNN (0x%04X)\n", chip8->inst.NNN);
            break;
        case 0x0D:
            //0xDXYN: draw sprite at (Vx, Vy) with a width of 8 and a height of N, read from memory location I
            // Screen pixels are XOR'd with sprite bits, 
            // VF (carry flag) is set if any screen pixels are set off, useful for collision detection
            printf("Draw N (%u) height sprite at coords V%X (0x%02X), V%X (0x%02X) from memory location I (0x%04X). "
                    "Set VF to 1 if any pixels are turned off\n", chip8->inst.N, chip8->inst.X, chip8->V[chip8->inst.X], 
                    chip8->inst.Y, chip8->V[chip8->inst.Y], chip8->I);
            break;
        default:
        printf("unimplemented opcode\n");
            break; //unimplemented or invalid opcode
    }
    }
#endif

//emulate 1 chip-8 instruction
void emulate_instruction(chip8_t *chip8, const config_t config) {
    (void)config;
    if (chip8->waiting_for_key) {
        for (uint8_t k = 0; k < 16; ++k) if (chip8->keypad[k]) { chip8->V[chip8->wait_register] = k; chip8->waiting_for_key = false; break; }
        if (chip8->waiting_for_key) return;
    }
    if (chip8->PC > 0xFFE) { chip8->state = QUIT; return; }
    //get next opcode from ram
    chip8->inst.opcode = (chip8->ram[chip8->PC] << 8 | chip8->ram[chip8->PC+1]);
    chip8->PC += 2;     //pre-increment program counter for next opcode

    //fill out current instruction format
    chip8->inst.NNN = chip8->inst.opcode & 0x0FFF;
    chip8->inst.NN = chip8->inst.opcode & 0x0FF; 
    chip8->inst.N = chip8->inst.opcode & 0x0F;
    chip8->inst.X = (chip8->inst.opcode >> 8) & 0x0F;  
    chip8->inst.Y = (chip8->inst.opcode >> 4) & 0x0F;    

#ifdef DEBUG
    print_debug_info(chip8);
#endif

    //emulate opcode
    switch ((chip8->inst.opcode >> 12) & 0x0F) {
        case 0x00:
            if (chip8->inst.NN == 0xE0) {
                //0x00E0: clear the screen
                memset(&chip8->display[0], false, sizeof chip8->display);
                chip8->draw_pending = true;

            } else if (chip8->inst.NN == 0xEE) {
                //0x00EE: return from subroutine
                //set program counter to last address on the subroutine stack (pop)
                //so that the next opcode will be gotten from that adddress
                if (chip8->stack_depth == 0) { chip8->state = QUIT; break; }
                chip8->PC = chip8->stack[--chip8->stack_depth];

            } else {
                //unimplemented/invalid opcode, may be 0xNNN for calling machine code routine for RCA1802
            }
            break;
        case 0x01:
            //0x1NNN: jumps to address NNN
            chip8->PC = chip8->inst.NNN;
            break;
        case 0x02:
            //0x2NNN: call subroutine at NNN
            //store current address to return to on subroutine stack (push)
            //and set program counter to subroutine address so that the next opcode
            //is gotten from there
            if (chip8->stack_depth >= 16) { chip8->state = QUIT; break; }
            chip8->stack[chip8->stack_depth++] = chip8->PC;
            chip8->PC = chip8->inst.NNN;
            break;
        case 0x03:
            //0x3XNN: check if Vx == NN, if so skip the next instruction
            if (chip8->V[chip8->inst.X] == chip8->inst.NN) {
                //skip next opcode/instruction
                chip8->PC += 2;
            }
            break;
        case 0x04:
            //0x4XNN: check if Vx != NN, if so skip the next instruction
            if (chip8->V[chip8->inst.X] != chip8->inst.NN) {
                //skip next opcode/instruction
                chip8->PC += 2;
            }
            break;
        case 0x05:
            //0x5XY0: check if Vx == Vy
            if (chip8->inst.N != 0) {
                break;  //wrong opcode
            }
            if (chip8->V[chip8->inst.X] == chip8->V[chip8->inst.Y]) {
                //skip next opcode/instruction
                chip8->PC += 2;
            }
            break;
        case 0x08:
            switch (chip8->inst.N) {
                case 0: chip8->V[chip8->inst.X] = chip8->V[chip8->inst.Y]; break;
                case 1: chip8->V[chip8->inst.X] |= chip8->V[chip8->inst.Y]; chip8->V[15] = 0; break;
                case 2: chip8->V[chip8->inst.X] &= chip8->V[chip8->inst.Y]; chip8->V[15] = 0; break;
                case 3: chip8->V[chip8->inst.X] ^= chip8->V[chip8->inst.Y]; chip8->V[15] = 0; break;
                case 4: { uint16_t sum = chip8->V[chip8->inst.X] + chip8->V[chip8->inst.Y]; chip8->V[15] = sum > 255; chip8->V[chip8->inst.X] = (uint8_t)sum; break; }
                case 5: { uint8_t x = chip8->V[chip8->inst.X], y = chip8->V[chip8->inst.Y]; chip8->V[15] = x >= y; chip8->V[chip8->inst.X] = x-y; break; }
                case 6: { uint8_t x = chip8->V[chip8->inst.X]; chip8->V[15] = x & 1; chip8->V[chip8->inst.X] = x >> 1; break; }
                case 7: { uint8_t x = chip8->V[chip8->inst.X], y = chip8->V[chip8->inst.Y]; chip8->V[15] = y >= x; chip8->V[chip8->inst.X] = y-x; break; }
                case 0xE: { uint8_t x = chip8->V[chip8->inst.X]; chip8->V[15] = x >> 7; chip8->V[chip8->inst.X] = x << 1; break; }
                default: break;
            }
            break;
        case 0x09:
            if (chip8->inst.N == 0 && chip8->V[chip8->inst.X] != chip8->V[chip8->inst.Y]) chip8->PC += 2;
            break;
        case 0x0B: chip8->PC = chip8->inst.NNN + chip8->V[0]; break;
        case 0x0C: chip8->V[chip8->inst.X] = (uint8_t)(rand() & chip8->inst.NN); break;
        case 0x06:
            //0x06XNN: set register Vx to NN
            chip8->V[chip8->inst.X] = chip8->inst.NN;
            break;
        case 0x07:
            //0x07XNN: add NN to Vx
            chip8->V[chip8->inst.X] += chip8->inst.NN;
            break;
        case 0x0A:
            //0xANNN: set index register I to NNN
            chip8->I = chip8->inst.NNN;
            break;
        case 0x0D: {
            //0xDXYN: draw sprite at (Vx, Vy) with a width of 8 and a height of N, read from memory location I
            // Screen pixels are XOR'd with sprite bits, 
            // VF (carry flag) is set if any screen pixels are set off, useful for collision detection
            uint8_t X_coord = chip8->V[chip8->inst.X] % 64;
            uint8_t Y_coord = chip8->V[chip8->inst.Y] % 32;
            const uint8_t original_X = X_coord; //original X value

            chip8->V[0xF] = 0;   //initialize carry flag to 0

            //loop over all N rows of the sprite
            for (uint8_t i = 0; i < chip8->inst.N; i++) {
                //get next byte/row of sprite data
                if (chip8->I + i >= sizeof chip8->ram) break;
                const uint8_t sprite_data = chip8->ram[chip8->I + i];
                X_coord = original_X;   //reset x for next row to draw

                for (int8_t j = 7; j >= 0; j--) {
                    //if sprite pixel bit is on and display pixel is on, set carry flag
                    bool *pixel = &chip8->display[Y_coord * config.window_width + X_coord];
                    const bool sprite_bit = (sprite_data & (1 << j));

                    if (sprite_bit && *pixel) {
                        chip8->V[0xF] = 1;
                    }

                    //XOR display pixel with sprite pixel/bit to set it on/off
                    *pixel ^= sprite_bit;

                    //stop drawing if right edge of screen is hit
                    X_coord = (X_coord + 1) % 64;
                }
                //stop drawing entire sprite if bottom edge of screen is hit
                Y_coord = (Y_coord + 1) % 32;

            }
            chip8->draw_pending = true;
            break;
        }
        case 0x0E:
            if (chip8->inst.NN == 0x9E && chip8->keypad[chip8->V[chip8->inst.X] & 0xF]) chip8->PC += 2;
            else if (chip8->inst.NN == 0xA1 && !chip8->keypad[chip8->V[chip8->inst.X] & 0xF]) chip8->PC += 2;
            break;
        case 0x0F:
            switch (chip8->inst.NN) {
                case 0x07: chip8->V[chip8->inst.X] = chip8->delay_timer; break;
                case 0x0A: chip8->waiting_for_key = true; chip8->wait_register = chip8->inst.X; return;
                case 0x15: chip8->delay_timer = chip8->V[chip8->inst.X]; break;
                case 0x18: chip8->sound_timer = chip8->V[chip8->inst.X]; break;
                case 0x1E: chip8->I += chip8->V[chip8->inst.X]; break;
                case 0x29: chip8->I = 0x50 + (chip8->V[chip8->inst.X] & 0xF) * 5; break;
                case 0x33: chip8->ram[chip8->I] = chip8->V[chip8->inst.X]/100; chip8->ram[chip8->I+1] = (chip8->V[chip8->inst.X]/10)%10; chip8->ram[chip8->I+2] = chip8->V[chip8->inst.X]%10; break;
                case 0x55: for (uint8_t i=0;i<=chip8->inst.X && chip8->I+i<sizeof chip8->ram;i++) chip8->ram[chip8->I+i]=chip8->V[i]; break;
                case 0x65: for (uint8_t i=0;i<=chip8->inst.X && chip8->I+i<sizeof chip8->ram;i++) chip8->V[i]=chip8->ram[chip8->I+i]; break;
                default: break;
            }
            break;
        default:
            break; //unimplemented or invalid opcode
    }
}

int main(int argc, char **argv) {
    //default usage message for args
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <rom_name> [scale]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    //initialize emulator config
    config_t config = {0};
    if (!set_config_from_args(&config, argc, argv)) {
        exit(EXIT_FAILURE);
    }
    if (argc > 2) {
        char *end = NULL;
        unsigned long scale = strtoul(argv[2], &end, 10);
        if (!end || *end || scale < 1 || scale > 64) { fprintf(stderr, "Scale must be between 1 and 64\n"); return EXIT_FAILURE; }
        config.scale_factor = (uint32_t)scale;
    }

    //initialize SDL
    sdl_t sdl = {0};
    if(!init_sdl(&sdl, config)) {
        final_cleanup(sdl);
        exit(EXIT_FAILURE);
    }

    //initialize chip8 machine
    chip8_t chip8 = {0};
    const char *rom_name = argv[1];
    if (!init_chip8(&chip8, rom_name)) {
        final_cleanup(sdl);
        exit(EXIT_FAILURE);
    }

    //initial screen clear to background color
    clear_screen(sdl, config);
    
    //main emulator loop
    uint64_t last_timer_tick = SDL_GetTicks();
    uint64_t timer_fraction = 0;
    uint64_t last_frame = 0;
    while (chip8.state != QUIT) {
        handle_input(&chip8);

        if (chip8.state == PAUSED) {
            continue;
        }

        // Run instructions independently from the 60 Hz timers.
        for (unsigned i = 0; i < 10 && chip8.state == RUNNING; ++i) emulate_instruction(&chip8, config);
        const uint64_t now = SDL_GetTicks();
        timer_fraction += (now - last_timer_tick) * 60;
        last_timer_tick = now;
        while (timer_fraction >= 1000) {
            if (chip8.delay_timer) --chip8.delay_timer;
            if (chip8.sound_timer) --chip8.sound_timer;
            timer_fraction -= 1000;
        }
        if (chip8.draw_pending || now - last_frame >= 1000 / 60) {
            update_screen(sdl, config, chip8);
            chip8.draw_pending = false;
            last_frame = now;
        }
        SDL_Delay(1);
    }

    //final cleanup
    final_cleanup(sdl);

    exit(EXIT_SUCCESS);
}
