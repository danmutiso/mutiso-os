#ifndef I8042_H
#define I8042_H

#define I8042_OK             0
#define I8042_TIMEOUT       -1
#define I8042_READ_ERROR    -2

int i8042_init(void);

#endif
