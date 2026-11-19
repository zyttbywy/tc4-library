#ifndef BMI270_H
#define BMI270_H

#include "Ifx_Types.h"

typedef enum
{
    Bmi270_Status_ok = 0,
    Bmi270_Status_port_error,
    Bmi270_Status_chip_id_error,
    Bmi270_Status_config_error
} Bmi270_Status;

typedef enum
{
    Bmi270_AccRange_2g = 0,
    Bmi270_AccRange_4g,
    Bmi270_AccRange_8g,
    Bmi270_AccRange_16g
} Bmi270_AccRange;

typedef enum
{
    Bmi270_GyroRange_2000dps = 0,
    Bmi270_GyroRange_1000dps,
    Bmi270_GyroRange_500dps,
    Bmi270_GyroRange_250dps,
    Bmi270_GyroRange_125dps
} Bmi270_GyroRange;

#define BMI270_ACC_RANGE_DEFAULT  (Bmi270_AccRange_8g)
#define BMI270_GYRO_RANGE_DEFAULT (Bmi270_GyroRange_2000dps)

extern volatile sint16 bmi270_acc_x;
extern volatile sint16 bmi270_acc_y;
extern volatile sint16 bmi270_acc_z;
extern volatile sint16 bmi270_gyro_x;
extern volatile sint16 bmi270_gyro_y;
extern volatile sint16 bmi270_gyro_z;
extern float32 bmi270_acc_lsb_per_g;
extern float32 bmi270_gyro_lsb_per_dps;
extern volatile uint8 bmi270_chip_id;

Bmi270_Status bmi270_init(void);
boolean bmi270_read_acc(void);
boolean bmi270_read_gyro(void);
boolean bmi270_read_acc_gyro(void);

static inline float32 bmi270_acc_to_g(sint16 value)
{
    return (float32)value / bmi270_acc_lsb_per_g;
}

static inline float32 bmi270_gyro_to_dps(sint16 value)
{
    return (float32)value / bmi270_gyro_lsb_per_dps;
}

#endif
