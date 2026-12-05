/* RemoteKIT pre Mac: appka bez ponuky. SDL si inak zalozi ponuku so skratkami Cmd+Q, Cmd+H a Cmd+M, a tie
   patria Amige (Cmd su jej klavesy). Okno zavrie gombik alebo Ctrl+F12, appku aj Dock. */
#import <Cocoa/Cocoa.h>

void mac_menu(void)
{
    [NSApp setMainMenu:[[NSMenu alloc] init]];
}
