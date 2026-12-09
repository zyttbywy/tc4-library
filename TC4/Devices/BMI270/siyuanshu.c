/* Mahony AHRS quaternion attitude estimator ported from the SeekFree RT1064
 * IMU660RA (BMI270) reference library to TC4Dx. */
#include "siyuanshu.h"

#include <math.h>
#include <string.h>

#include "Devices/BMI270/bmi270.h"
#include "Devices/BMI270/bmi270_port.h"
#include "Devices/IPS200/ips200.h"

#define SIYUANSHU_DEG_TO_RAD   (0.01745329252f)
#define SIYUANSHU_RAD_TO_DEG   (57.29577951f)

/* ------------------------------------------------------------------ */
/*  全局状态                                                            */
/* ------------------------------------------------------------------ */

/* PI 控制器误差积分 */
static float I_ex = 0.0f;
static float I_ey = 0.0f;
static float I_ez = 0.0f;

/* 单位四元数（初始姿态：水平静止） */
float Q_info_q0 = 1.0f;
float Q_info_q1 = 0.0f;
float Q_info_q2 = 0.0f;
float Q_info_q3 = 0.0f;

/* 欧拉角输出（单位：度） */
float eulerAngle_pitch = 0.0f;
float eulerAngle_roll  = 0.0f;
float eulerAngle_yaw   = 0.0f;

/* Mahony 滤波器增益
 * kp：加速度计对陀螺仪的比例修正力度，越大收敛越快但越容易抖动
 * ki：消除陀螺仪长期零偏漂移的积分增益，通常远小于 kp */
static const float icm_kp = 1.0f;
static const float icm_ki = 0.005f;

/* 陀螺仪零偏（由 gyroOffsetInit 计算，单位：LSB） */
float gx_offset = 0.0f;
float gy_offset = 0.0f;
float gz_offset = 0.0f;

/* 滤波后的传感器数据（单位：g / rad·s^-1） */
static float Angle_ax = 0.0f;
static float Angle_ay = 0.0f;
static float Angle_az = 0.0f;
static float Angle_gx = 0.0f;
static float Angle_gy = 0.0f;
static float Angle_gz = 0.0f;

/* ------------------------------------------------------------------ */
/*  重置姿态与滤波器内部状态                                             */
/* ------------------------------------------------------------------ */
void siyuanshu_reset(void)
{
    I_ex = 0.0f;
    I_ey = 0.0f;
    I_ez = 0.0f;

    Q_info_q0 = 1.0f;
    Q_info_q1 = 0.0f;
    Q_info_q2 = 0.0f;
    Q_info_q3 = 0.0f;

    eulerAngle_pitch = 0.0f;
    eulerAngle_roll  = 0.0f;
    eulerAngle_yaw   = 0.0f;

    Angle_ax = 0.0f;
    Angle_ay = 0.0f;
    Angle_az = 0.0f;
    Angle_gx = 0.0f;
    Angle_gy = 0.0f;
    Angle_gz = 0.0f;
}

/* ------------------------------------------------------------------ */
/*  快速平方根倒数（Quake III 算法，使用 memcpy 避免严格别名未定义行为）  */
/* ------------------------------------------------------------------ */
float invSqrt(float x)
{
    float halfx;
    float y;
    uint32 i;

    if (x <= 0.0f)
    {
        return 0.0f;
    }

    halfx = 0.5f * x;
    y = x;
    (void)memcpy(&i, &y, sizeof(i));
    i = 0x5f3759dfU - (i >> 1U);
    (void)memcpy(&y, &i, sizeof(y));
    y = y * (1.5f - (halfx * y * y)); /* 一次 Newton-Raphson 迭代 */
    return y;
}

/* ------------------------------------------------------------------ */
/*  陀螺仪零偏标定                                                      */
/*  需在 bmi270_init() 成功并上电静置后调用一次；期间设备必须保持静止    */
/* ------------------------------------------------------------------ */
void gyroOffsetInit(void)
{
    const uint32 samples = 500U;
    uint32 validSamples = 0U;
    uint32 i;

    gx_offset = 0.0f;
    gy_offset = 0.0f;
    gz_offset = 0.0f;

    /* 等待陀螺仪上电稳定（至少 500 ms） */
    bmi270_port_delay_ms(500U);

    for (i = 0U; i < samples; ++i)
    {
        if (bmi270_read_gyro() != FALSE)
        {
            gx_offset += (float)bmi270_gyro_x;
            gy_offset += (float)bmi270_gyro_y;
            gz_offset += (float)bmi270_gyro_z;
            ++validSamples;
        }
        bmi270_port_delay_ms(3U);
    }

    if (validSamples > 0U)
    {
        float invN = 1.0f / (float)validSamples;
        gx_offset *= invN;
        gy_offset *= invN;
        gz_offset *= invN;
    }
}

/* ------------------------------------------------------------------ */
/*  传感器数据读取与单位换算                                             */
/*  需在每个控制周期（delta_T）读取 BMI270 原始数据后调用                */
/* ------------------------------------------------------------------ */
void icmGetValues(void)
{
    /* 加速度计：一阶低通滤波 + LSB -> g（自动跟随 BMI270 当前量程，默认 ±8g: 4096 LSB/g） */
    const float alpha    = 0.5f;
    const float oneAlpha = 1.0f - alpha;
    float accScale  = (bmi270_acc_lsb_per_g > 0.0f)
                          ? (1.0f / bmi270_acc_lsb_per_g)
                          : (1.0f / 4096.0f);

    /* 陀螺仪：LSB -> rad/s（自动跟随 BMI270 当前量程，默认 ±2000°/s: 16.4 LSB/(°/s)） */
    float gyroScale = (bmi270_gyro_lsb_per_dps > 0.0f)
                          ? (SIYUANSHU_DEG_TO_RAD / bmi270_gyro_lsb_per_dps)
                          : (SIYUANSHU_DEG_TO_RAD / 16.4f);

    Angle_ax = (alpha * ((float)bmi270_acc_x * accScale)) + (oneAlpha * Angle_ax);
    Angle_ay = (alpha * ((float)bmi270_acc_y * accScale)) + (oneAlpha * Angle_ay);
    Angle_az = (alpha * ((float)bmi270_acc_z * accScale)) + (oneAlpha * Angle_az);

    Angle_gx = ((float)bmi270_gyro_x - gx_offset) * gyroScale;
    Angle_gy = ((float)bmi270_gyro_y - gy_offset) * gyroScale;
    Angle_gz = ((float)bmi270_gyro_z - gz_offset) * gyroScale;
}

/* ------------------------------------------------------------------ */
/*  Mahony AHRS 姿态解算                                               */
/*  基于互补滤波 + PI 控制器修正陀螺仪漂移                              */
/*  参考：Mahony et al., IEEE Trans. Automat. Contr., 2008             */
/* ------------------------------------------------------------------ */
void icmAHRSupdate(void)
{
    /* ---------- 0. 读取当前四元数 ---------- */
    float q0 = Q_info_q0;
    float q1 = Q_info_q1;
    float q2 = Q_info_q2;
    float q3 = Q_info_q3;

    /* ---------- 1. 归一化加速度计 ---------- */
    float ax = Angle_ax;
    float ay = Angle_ay;
    float az = Angle_az;
    float normSq = (ax * ax) + (ay * ay) + (az * az);
    float norm;

    /* 自由落体 / 传感器故障保护：模长接近 0 时跳过本帧 */
    if (normSq < 1e-6f)
    {
        return;
    }

    norm = invSqrt(normSq);
    ax *= norm;
    ay *= norm;
    az *= norm;

    /* ---------- 2. 由当前四元数估计重力方向（机体系） ---------- */
    {
        float q0q1 = q0 * q1;
        float q0q2 = q0 * q2;
        float q1q3 = q1 * q3;
        float q2q3 = q2 * q3;
        float q0q0 = q0 * q0;
        float q1q1 = q1 * q1;
        float q2q2 = q2 * q2;
        float q3q3 = q3 * q3;

        float vx = 2.0f * (q1q3 - q0q2);
        float vy = 2.0f * (q0q1 + q2q3);
        float vz = q0q0 - q1q1 - q2q2 + q3q3;

        /* ---------- 3. 叉积误差（加速计观测 x 姿态估计） ---------- */
        float ex = (ay * vz) - (az * vy);
        float ey = (az * vx) - (ax * vz);
        float ez = (ax * vy) - (ay * vx);

        /* ---------- 4. PI 控制器补偿陀螺仪 ---------- */
        float gx;
        float gy;
        float gz;
        float halfT = HALF_T;
        float dq0;
        float dq1;
        float dq2;
        float dq3;

        I_ex += icm_ki * ex * delta_T;
        I_ey += icm_ki * ey * delta_T;
        I_ez += icm_ki * ez * delta_T;

        gx = Angle_gx + (icm_kp * ex) + I_ex;
        gy = Angle_gy + (icm_kp * ey) + I_ey;
        gz = Angle_gz + (icm_kp * ez) + I_ez;

        /* ---------- 5. 四元数微分方程（一阶 Runge-Kutta） ---------- */
        dq0 = ((-q1 * gx) - (q2 * gy) - (q3 * gz)) * halfT;
        dq1 = (( q0 * gx) + (q2 * gz) - (q3 * gy)) * halfT;
        dq2 = (( q0 * gy) - (q1 * gz) + (q3 * gx)) * halfT;
        dq3 = (( q0 * gz) + (q1 * gy) - (q2 * gx)) * halfT;

        q0 += dq0;
        q1 += dq1;
        q2 += dq2;
        q3 += dq3;
    }

    /* ---------- 6. 四元数归一化 ---------- */
    norm = invSqrt((q0 * q0) + (q1 * q1) + (q2 * q2) + (q3 * q3));
    Q_info_q0 = q0 * norm;
    Q_info_q1 = q1 * norm;
    Q_info_q2 = q2 * norm;
    Q_info_q3 = q3 * norm;

    /* ---------- 7. 四元数 -> 欧拉角（ZYX 顺序，单位：度） ---------- */
    {
        float nq0 = Q_info_q0;
        float nq1 = Q_info_q1;
        float nq2 = Q_info_q2;
        float nq3 = Q_info_q3;

        /* pitch：asin 限幅在 [-1, 1] 防止 NaN */
        float sinp = 2.0f * ((nq0 * nq2) - (nq1 * nq3));
        if (sinp > 1.0f)
        {
            sinp = 1.0f;
        }
        else if (sinp < -1.0f)
        {
            sinp = -1.0f;
        }

        eulerAngle_pitch = asinf(sinp) * SIYUANSHU_RAD_TO_DEG;

        eulerAngle_roll = atan2f(2.0f * ((nq2 * nq3) + (nq0 * nq1)),
                                 1.0f - (2.0f * ((nq1 * nq1) + (nq2 * nq2))))
                          * SIYUANSHU_RAD_TO_DEG;

        eulerAngle_yaw = atan2f(2.0f * ((nq1 * nq2) + (nq0 * nq3)),
                                1.0f - (2.0f * ((nq2 * nq2) + (nq3 * nq3))))
                         * SIYUANSHU_RAD_TO_DEG;
    }
}

/* ------------------------------------------------------------------ */
/*  便捷周期更新：一次性读取 BMI270 加速度与陀螺仪并完成姿态解算         */
/* ------------------------------------------------------------------ */
boolean siyuanshu_update_from_bmi270(void)
{
    if (bmi270_read_acc_gyro() == FALSE)
    {
        return FALSE;
    }

    icmGetValues();
    icmAHRSupdate();
    return TRUE;
}

/* ------------------------------------------------------------------ */
/*  显示函数（IPS200 屏幕）                                             */
/* ------------------------------------------------------------------ */
void imu660ra_euler_show(void)
{
    ips200_show_float(0U,   0U, (double)eulerAngle_yaw,   3U, 2U);
    ips200_show_float(0U,  16U, (double)eulerAngle_roll,  3U, 2U);
    ips200_show_float(0U,  32U, (double)eulerAngle_pitch, 3U, 2U);
    ips200_show_int(80U,    0U, (sint32)bmi270_gyro_x,    5U);
    ips200_show_int(80U,   16U, (sint32)bmi270_gyro_y,    5U);
    ips200_show_int(80U,   32U, (sint32)bmi270_gyro_z,    5U);
    ips200_show_int(80U,   48U, (sint32)bmi270_acc_x,     5U);
    ips200_show_int(80U,   64U, (sint32)bmi270_acc_y,     5U);
    ips200_show_int(80U,   80U, (sint32)bmi270_acc_z,     5U);
}
