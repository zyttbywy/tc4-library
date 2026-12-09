#ifndef SIYUANSHU_H
#define SIYUANSHU_H

#include "Ifx_Types.h"

/* 采样周期 5ms，频率 200Hz */
#ifndef delta_T
#define delta_T     (0.005f)
#endif
#define HALF_T      (0.5f * delta_T)

/* 单位四元数（初始姿态：水平静止） */
extern float Q_info_q0;
extern float Q_info_q1;
extern float Q_info_q2;
extern float Q_info_q3;

/* 欧拉角（单位：度） */
extern float eulerAngle_yaw;
extern float eulerAngle_pitch;
extern float eulerAngle_roll;

/* 陀螺仪零偏（单位：LSB） */
extern float gx_offset;
extern float gy_offset;
extern float gz_offset;

void    siyuanshu_reset(void);
void    gyroOffsetInit(void);
float   invSqrt(float x);
void    icmGetValues(void);
void    icmAHRSupdate(void);
boolean siyuanshu_update_from_bmi270(void);
void    imu660ra_euler_show(void);

#endif /* SIYUANSHU_H */
