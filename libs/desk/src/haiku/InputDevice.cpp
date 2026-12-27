// A device for Haiku's input_server that has no hardware: it takes what the person at the other end typed and clicked
// from a port and hands it on as a keyboard and a tablet would. It believes nothing: every value is checked, and what
// is held down is let go of when the program that sent it ends.
#include "InputPost.h"
#include "RemoteInput.h"

#include <InterfaceDefs.h>
#include <Message.h>
#include <View.h>
#include <add-ons/input_server/InputServerDevice.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

extern "C" __attribute__((visibility("default"))) BInputServerDevice* instantiate_input_device()
{
    return new RemoteInput;
}
