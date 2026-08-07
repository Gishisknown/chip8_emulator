#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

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
} config_t;

//emulator states
typedef enum {
    QUIT,
    RUNNING,
    PAUSED,
} emulator_state_t;

//chip8 machine object
typedef struct {
    emulator_state_t state;
    uint8_t ram[0x1000];    //4096 bytes of memory in the chip-8
    bool display[64*32];    //emulate original chip8 pixels
    uint16_t stack[12];     //subroutine stack
    uint8_t V[16];          //data registers V0-VF
    uint16_t I;             //index register
    uint16_t PC;            //program counter
    uint8_t delay_timer;    //decrements at 60hz when >0
    uint8_t sound_timer;    //decrements at 60hz and will play a tone when >0
    bool keypad[16];        //hexadecimal keypad 0x0-0xF
    const char *rom_name;         //currently running ROM
} chip8_t;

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
    memcpy(&chip8->ram[0], font, sizeof(font));

    //open ROM file
    FILE *rom = fopen(rom_name, "rb");
    if (!rom) {
        SDL_Log("ROM file %s is invalid or does not exist\n", rom_name);
        return false;
    }

    //get/check ROM size
    fseek(rom, 0, SEEK_END);
    const size_t rom_size = ftell(rom);
    const size_t max_size = sizeof chip8->ram - entry_point;
    rewind(rom);
    
    if (rom_size > max_size) {
        SDL_Log("ROM file %s is too big, ROM size: %llu, Max size allowed: %llu", rom_name, (unsigned long long)rom_size, (unsigned long long)max_size);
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
                        break;
                }
                break;
            case SDL_EVENT_KEY_UP:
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

void update_screen(const sdl_t sdl) {
    SDL_RenderPresent(sdl.renderer);
}

int main(int argc, char **argv) {
    //default usage message for args
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <rom_name>\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    //initialize emulator config
    config_t config = {0};
    if (!set_config_from_args(&config, argc, argv)) {
        exit(EXIT_FAILURE);
    }

    //initialize SDL
    sdl_t sdl = {0};
    if(!init_sdl(&sdl, config)) {
        exit(EXIT_FAILURE);
    }

    //initialize chip8 machine
    chip8_t chip8 = {0};
    const char *rom_name = argv[1];
    if (!init_chip8(&chip8, rom_name)) {
        exit(EXIT_FAILURE);
    }

    //initial screen clear to background color
    clear_screen(sdl, config);
    
    //main emulator loop
    while (chip8.state != QUIT) {
        handle_input(&chip8);

        if (chip8.state == PAUSED) {
            continue;
        }

        //delay for about 60hz/60fps (16.67 ms)
        SDL_Delay(16);

        update_screen(sdl);
    }

    //final cleanup
    final_cleanup(sdl);

    exit(EXIT_SUCCESS);
}