
#include <stdio.h>
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_err.h"

#define SDA  GPIO_NUM_21
#define SCL  GPIO_NUM_22

#define CH0  GPIO_NUM_25
#define CH1  GPIO_NUM_26

#define MUX_ADDR     0x70
#define DRIVER_ADDR  0x5A

volatile int ch0_count = 0;
volatile int ch1_count = 0;

// Count falling edges on each channel
void ch0_isr(void *arg) { ch0_count++; }
void ch1_isr(void *arg) { ch1_count++; }

extern "C" void app_main(void)
{
    printf("\n=== PROJECT GEORDI - BLOCK 1 PCB TEST ===\n\n");

    // Initialize I2C
    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_cfg.i2c_port = I2C_NUM_0;
    bus_cfg.sda_io_num = SDA;
    bus_cfg.scl_io_num = SCL;
    bus_cfg.glitch_ignore_cnt = 7;
    bus_cfg.flags.enable_internal_pullup = true;

    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));

    // TEST 1: Detect multiplexer
    bool detected = i2c_master_probe(bus, MUX_ADDR, 1000) == ESP_OK;
    printf("[TEST 1] Multiplexer: %s\n", detected ? "PASS" : "FAIL");

    if (!detected) return;

    // Register multiplexer
    i2c_device_config_t mux_cfg = {};
    mux_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    mux_cfg.device_address = MUX_ADDR;
    mux_cfg.scl_speed_hz = 100000;

    i2c_master_dev_handle_t mux;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &mux_cfg, &mux));

    // TEST 2: Enable CH0
    uint8_t channel = 0x01;
    bool enabled = i2c_master_transmit(mux, &channel, 1, 1000) == ESP_OK;
    printf("[TEST 2] Enable CH0: %s\n", enabled ? "PASS" : "FAIL");

    if (!enabled) return;

    // TEST 3: Detect motor driver
    bool driver = i2c_master_probe(bus, DRIVER_ADDR, 1000) == ESP_OK;
    printf("[TEST 3] Motor Driver: %s\n", driver ? "PASS" : "NOT CONNECTED");

    // TEST 4: Disable CH0
    channel = 0x00;
    bool disabled = i2c_master_transmit(mux, &channel, 1, 1000) == ESP_OK;
    printf("[TEST 4] Disable CH0: %s\n", disabled ? "PASS" : "FAIL");

    if (!disabled) return;

    // Configure CH0/CH1 monitoring pins
    gpio_config_t gpio_cfg = {};
    gpio_cfg.pin_bit_mask = (1ULL << CH0) | (1ULL << CH1);
    gpio_cfg.mode = GPIO_MODE_INPUT;
    gpio_cfg.intr_type = GPIO_INTR_NEGEDGE;

    ESP_ERROR_CHECK(gpio_config(&gpio_cfg));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));

    ESP_ERROR_CHECK(gpio_isr_handler_add(CH0, ch0_isr, NULL));
    ESP_ERROR_CHECK(gpio_isr_handler_add(CH1, ch1_isr, NULL));

    // TEST 5A: Enable CH0 and count clock edges
    channel = 0x01;
    ESP_ERROR_CHECK(i2c_master_transmit(mux, &channel, 1, 1000));

    ch0_count = 0;
    ch1_count = 0;

    for (int i = 0; i < 40; i++) {
        (void)i2c_master_probe(bus, DRIVER_ADDR, 100);
    }

    bool test5a = ch0_count > 0 && ch1_count == 0;

    printf("\n[TEST 5A] CH0 Enabled\n");
    printf("  CH0 edges: %d\n", ch0_count);
    printf("  CH1 edges: %d\n", ch1_count);
    printf("  Result: %s\n", test5a ? "PASS" : "FAIL");

    // TEST 5B: Disable all channels and test again
    channel = 0x00;
    ESP_ERROR_CHECK(i2c_master_transmit(mux, &channel, 1, 1000));

    ch0_count = 0;
    ch1_count = 0;

    for (int i = 0; i < 40; i++) {
        (void)i2c_master_probe(bus, DRIVER_ADDR, 100);
    }

    bool test5b = ch0_count == 0 && ch1_count == 0;

    printf("\n[TEST 5B] All Channels Disabled\n");
    printf("  CH0 edges: %d\n", ch0_count);
    printf("  CH1 edges: %d\n", ch1_count);
    printf("  Result: %s\n", test5b ? "PASS" : "FAIL");

    printf("\n=== TEST COMPLETE ===\n");

    gpio_isr_handler_remove(CH0);
    gpio_isr_handler_remove(CH1);
    gpio_uninstall_isr_service();

    i2c_master_bus_rm_device(mux);
    i2c_del_master_bus(bus);
}
