#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

#include <SDL3/SDL.h>

//initialize SDL
bool init_sdl(void) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        SDL_Log("Could not initialize SDL: %s\n", SDL_GetError());
        return false;
    }

    //initialized with no errors
    return true;
}

//final cleanup
void final_cleanup(void) {
    //shuts down SDL
    SDL_Quit();
}

int main(int argc, char **argv) {
    (void) argc;
    (void) argv;

    //initialize SDL
    if(!init_sdl()) {
        exit(EXIT_FAILURE);
    }

    //final cleanup
    final_cleanup();

    exit(EXIT_SUCCESS);
}