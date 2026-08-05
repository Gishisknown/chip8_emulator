#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

#include <SDL3/SDL.h>

//initialize SDL
bool init_sdl(void) {
    if (SDL_init(SDL_INIT_VIDEO | SDL_INIT_ AUDIO | SDL_INIT_TIMER) != 0) {
        SDL_Log("Could not initialize SDL: %S\n", SDL_GetError());
        return false;
    }

    //initialized with no errors
    return true;
}

//final cleanup
void final_cleanup(void) {

}

int main(int argc, char **argv) {
    (void) argc;
    (void) argv;

    if(!init_sdl()) {
        exit(EXIT_FAILURE);
    }

    exit(EXIT_SUCCESS);
}