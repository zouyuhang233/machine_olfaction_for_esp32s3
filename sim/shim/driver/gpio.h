/*
 * driver/gpio.h -- PC 仿真垫片
 *
 * bsp.h / board_pins.h 用 GPIO_NUM_x 描述接线。仿真不碰硬件，
 * 只需要这些枚举存在即可编译。
 */
#pragma once

typedef enum {
    GPIO_NUM_NC = -1,
    GPIO_NUM_0 = 0,  GPIO_NUM_1,  GPIO_NUM_2,  GPIO_NUM_3,  GPIO_NUM_4,
    GPIO_NUM_5,      GPIO_NUM_6,  GPIO_NUM_7,  GPIO_NUM_8,  GPIO_NUM_9,
    GPIO_NUM_10,     GPIO_NUM_11, GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14,
    GPIO_NUM_15,     GPIO_NUM_16, GPIO_NUM_17, GPIO_NUM_18, GPIO_NUM_19,
    GPIO_NUM_20,     GPIO_NUM_21, GPIO_NUM_26, GPIO_NUM_38, GPIO_NUM_43,
    GPIO_NUM_44,     GPIO_NUM_45, GPIO_NUM_46, GPIO_NUM_47, GPIO_NUM_48,
} gpio_num_t;