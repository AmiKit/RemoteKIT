/* RemoteKIT pre Mac: appka bez ponuky. SDL si inak zalozi ponuku so skratkami Cmd+Q, Cmd+H a Cmd+M, a tie
   patria Amige (Cmd su jej klavesy). Okno zavrie gombik alebo Ctrl+F12, appku aj Dock. */
#import <Cocoa/Cocoa.h>
#include <SDL2/SDL_syswm.h>

void mac_menu(void)
{
    [NSApp setMainMenu:[[NSMenu alloc] init]];
}

/* Monitor, na ktorom okno lezi (usable: bez listy a Docku), v suradniciach SDL. SDL 2 pozna na Macu len monitory zo
   startu appky: pri inom by vratilo najblizsi z nich, pri odpojenom same nuly. */
void mac_monitor(SDL_Window *win, int usable, SDL_Rect *r)
{
    @autoreleasepool {                  /* ako kazda funkcia SDL: slucka okna po AppKite sama neuprace */
        SDL_SysWMinfo wm;
        SDL_VERSION(&wm.version);
        NSScreen *s = SDL_GetWindowWMInfo(win, &wm) ? wm.info.cocoa.window.screen : nil;
        if (s) {
            NSRect f = usable ? s.visibleFrame : s.frame;
            *r = (SDL_Rect){ (int)f.origin.x, (int)(CGDisplayPixelsHigh(kCGDirectMainDisplay) - NSMaxY(f)),
                             (int)f.size.width, (int)f.size.height };
        }
    }
}
