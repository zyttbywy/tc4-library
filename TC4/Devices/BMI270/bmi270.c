/* BMI270 driver adapted for the TC4 project. The configuration image is the
 * BMI270 image supplied by the referenced IMU660RA library and is linked from
 * Devices/SCC8660/zf_device_config.a. */
#include "bmi270.h"

#include "Cpu/Std/IfxCpu.h"
#include "Devices/BMI270/bmi270_port.h"

#define BMI270_CHIP_ID_REG      (0x00U)
#define BMI270_CHIP_ID_VALUE    (0x24U)
#define BMI270_ACC_DATA_REG     (0x0CU)
#define BMI270_GYRO_DATA_REG    (0x12U)
#define BMI270_PWR_CONF_REG     (0x7CU)
#define BMI270_PWR_CTRL_REG     (0x7DU)
#define BMI270_INIT_CTRL_REG    (0x59U)
#define BMI270_INIT_ADDR_0_REG  (0x5BU)
#define BMI270_INIT_ADDR_1_REG  (0x5CU)
#define BMI270_INIT_DATA_REG    (0x5EU)
#define BMI270_INTERNAL_STATUS  (0x21U)
#define BMI270_ACC_CONF_REG     (0x40U)
#define BMI270_ACC_RANGE_REG    (0x41U)
#define BMI270_GYR_CONF_REG     (0x42U)
#define BMI270_GYR_RANGE_REG    (0x43U)

#define BMI270_CONFIG_SIZE      (8192U)
#define BMI270_CONFIG_OK        (0x01U)

extern const unsigned char imu660ra_config_file[BMI270_CONFIG_SIZE];

volatile sint16 bmi270_acc_x = 0;
volatile sint16 bmi270_acc_y = 0;
volatile sint16 bmi270_acc_z = 0;
volatile sint16 bmi270_gyro_x = 0;
volatile sint16 bmi270_gyro_y = 0;
volatile sint16 bmi270_gyro_z = 0;
float32 bmi270_acc_lsb_per_g = 4096.0F;
float32 bmi270_gyro_lsb_per_dps = 16.4F;
volatile uint8 bmi270_chip_id = 0U;

static boolean bmi270_write8(uint8 reg, uint8 value)
{
    return bmi270_port_write(reg, &value, 1U);
}

static boolean bmi270_read8(uint8 reg, uint8 *value)
{
    return bmi270_port_read(reg, value, 1U);
}

static sint16 bmi270_s16(const uint8 *data)
{
    return (sint16)((uint16)data[0] | ((uint16)data[1] << 8U));
}

static boolean bmi270_set_ranges(void)
{
    uint8 accRange;
    uint8 gyroRange;

    switch (BMI270_ACC_RANGE_DEFAULT)
    {
        case Bmi270_AccRange_2g:  accRange = 0x00U; bmi270_acc_lsb_per_g = 16384.0F; break;
        case Bmi270_AccRange_4g:  accRange = 0x01U; bmi270_acc_lsb_per_g = 8192.0F;  break;
        case Bmi270_AccRange_8g:  accRange = 0x02U; bmi270_acc_lsb_per_g = 4096.0F;  break;
        case Bmi270_AccRange_16g: accRange = 0x03U; bmi270_acc_lsb_per_g = 2048.0F;  break;
        default: return FALSE;
    }

    switch (BMI270_GYRO_RANGE_DEFAULT)
    {
        case Bmi270_GyroRange_2000dps: gyroRange = 0x00U; bmi270_gyro_lsb_per_dps = 16.4F;  break;
        case Bmi270_GyroRange_1000dps: gyroRange = 0x01U; bmi270_gyro_lsb_per_dps = 32.8F;  break;
        case Bmi270_GyroRange_500dps:  gyroRange = 0x02U; bmi270_gyro_lsb_per_dps = 65.6F;  break;
        case Bmi270_GyroRange_250dps:  gyroRange = 0x03U; bmi270_gyro_lsb_per_dps = 131.2F; break;
        case Bmi270_GyroRange_125dps:  gyroRange = 0x04U; bmi270_gyro_lsb_per_dps = 262.4F; break;
        default: return FALSE;
    }

    return bmi270_write8(BMI270_ACC_RANGE_REG, accRange) &&
           bmi270_write8(BMI270_GYR_RANGE_REG, gyroRange);
}

Bmi270_Status bmi270_init(void)
{
    uint8 status;
    uint8 initAddress;
    uint8 chipId;

    if (bmi270_port_init() == FALSE)
    {
        return Bmi270_Status_port_error;
    }

    bmi270_port_delay_ms(20U);
    if (bmi270_read8(BMI270_CHIP_ID_REG, &chipId) == FALSE)
    {
        return Bmi270_Status_port_error;
    }
    bmi270_chip_id = chipId;
    if (bmi270_chip_id != BMI270_CHIP_ID_VALUE)
    {
        return Bmi270_Status_chip_id_error;
    }

    if (bmi270_write8(BMI270_PWR_CONF_REG, 0x00U) == FALSE)
    {
        return Bmi270_Status_port_error;
    }
    bmi270_port_delay_ms(1U);
    if (bmi270_write8(BMI270_INIT_CTRL_REG, 0x00U) == FALSE)
    {
        return Bmi270_Status_port_error;
    }

    /* The BMI270 requires its 8 KiB image to be written at INIT_DATA. Keep
     * INIT_ADDR at zero for the complete image, as in the IMU660RA example. */
    initAddress = 0U;
    if ((bmi270_write8(BMI270_INIT_ADDR_0_REG, initAddress) == FALSE) ||
        (bmi270_write8(BMI270_INIT_ADDR_1_REG, initAddress) == FALSE) ||
        (bmi270_port_write(BMI270_INIT_DATA_REG,
                           (const uint8 *)imu660ra_config_file,
                           BMI270_CONFIG_SIZE) == FALSE) ||
        (bmi270_write8(BMI270_INIT_CTRL_REG, 0x01U) == FALSE))
    {
        return Bmi270_Status_config_error;
    }
    bmi270_port_delay_ms(20U);

    if ((bmi270_read8(BMI270_INTERNAL_STATUS, &status) == FALSE) ||
        (status != BMI270_CONFIG_OK))
    {
        return Bmi270_Status_config_error;
    }

    if ((bmi270_write8(BMI270_PWR_CTRL_REG, 0x0EU) == FALSE) ||
        (bmi270_write8(BMI270_ACC_CONF_REG, 0xA7U) == FALSE) ||
        (bmi270_write8(BMI270_GYR_CONF_REG, 0xA9U) == FALSE) ||
        (bmi270_set_ranges() == FALSE))
    {
        return Bmi270_Status_port_error;
    }
    bmi270_port_delay_ms(2U);

    return Bmi270_Status_ok;
}

boolean bmi270_read_acc(void)
{
    uint8 data[6];
    if (bmi270_port_read(BMI270_ACC_DATA_REG, data, sizeof(data)) == FALSE)
    {
        return FALSE;
    }
    bmi270_acc_x = bmi270_s16(&data[0]);
    bmi270_acc_y = bmi270_s16(&data[2]);
    bmi270_acc_z = bmi270_s16(&data[4]);
    return TRUE;
}

boolean bmi270_read_gyro(void)
{
    uint8 data[6];
    if (bmi270_port_read(BMI270_GYRO_DATA_REG, data, sizeof(data)) == FALSE)
    {
        return FALSE;
    }
    bmi270_gyro_x = bmi270_s16(&data[0]);
    bmi270_gyro_y = bmi270_s16(&data[2]);
    bmi270_gyro_z = bmi270_s16(&data[4]);
    return TRUE;
}

boolean bmi270_read_acc_gyro(void)
{
    uint8 data[12];
    if (bmi270_port_read(BMI270_ACC_DATA_REG, data, sizeof(data)) == FALSE)
    {
        return FALSE;
    }
    bmi270_acc_x = bmi270_s16(&data[0]);
    bmi270_acc_y = bmi270_s16(&data[2]);
    bmi270_acc_z = bmi270_s16(&data[4]);
    bmi270_gyro_x = bmi270_s16(&data[6]);
    bmi270_gyro_y = bmi270_s16(&data[8]);
    bmi270_gyro_z = bmi270_s16(&data[10]);
    return TRUE;
}
