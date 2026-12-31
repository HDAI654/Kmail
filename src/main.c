#include "app.h"

/* Keep the process entry point independent of UI and networking details. */
int main(void)
{
    return app_run();
}
