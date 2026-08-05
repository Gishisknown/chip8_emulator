#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

#include <SDL3/SDL.h>

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
} sdl_t;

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
        .bg_color = 0xFFFF00FF,
        .scale_factor = 20,
    };

    //override defaults from passed in args
    for (int i = 1; i < argc; i++) {
        (void)argv[i];
    }

    return true;
}

//final cleanup
void final_cleanup(const sdl_t sdl) {
    //shuts down SDL
    SDL_DestroyRenderer(sdl.renderer);
    SDL_DestroyWindow(sdl.window);
    SDL_Quit();
}

//handle user input
void handle_input(void) {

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

    //initial screen clear to background color
    clear_screen(sdl, config);
    
    //main emulator loop
    while (true) {
        handle_input();

        //delay for about 60hz/60fps (16.67 ms)
        SDL_Delay(16);

        update_screen(sdl);
    }

    //final cleanup
    final_cleanup(sdl);

    exit(EXIT_SUCCESS);
}