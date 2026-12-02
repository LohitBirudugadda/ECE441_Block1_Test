
#include <stdio.h>
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// I2C bus and multiplexer handles
i2c_master_bus_handle_t bus;
i2c_master_dev_handle_t u1, u2;

// Clock pulse counters for CH0 and CH8
volatile int ch0 = 0;
volatile int ch8 = 0;

// Count falling edges on each SCL line
void IRAM_ATTR count0(void *) { ch0++; }
void IRAM_ATTR count8(void *) { ch8++; }

// Enable a channel (0x01) or disable all (0x00)
bool select(i2c_master_dev_handle_t mux, uint8_t value) {
    return i2c_master_transmit(mux, &value, 1, 1000) == ESP_OK;
}

// Check whether a device responds at an I2C address
bool probe(uint8_t address) {
    return i2c_master_probe(bus, address, 1000) == ESP_OK;
}

// Generate clock pulses and count them
void generate_clocks() {
    ch0 = 0;
    ch8 = 0;

    // Probing 0x5A generates I2C clock pulses
    for (int i = 0; i < 30; i++) {
        i2c_master_probe(bus, 0x5A, 100);
    }

    vTaskDelay(pdMS_TO_TICKS(20));
}

// TESTS 2-6: Channel routing, isolation and driver
void test_channel(const char *name,
                  i2c_master_dev_handle_t mux,
                  bool is_ch0) {

    printf("\n--- %s ---\n", name);

    // Disable both multiplexers before starting
    select(u1, 0x00);
    select(u2, 0x00);

    // TEST 2 or 3: Enable CH0 or CH8
    bool enabled = select(mux, 0x01);

    if (!enabled) {
        printf("Channel enable: FAIL\n");
        return;
    }

    generate_clocks();

    printf("CH0 clock pulses: %d\n", ch0);
    printf("CH8 clock pulses: %d\n", ch8);

    // TEST 4: Selected channel should receive clocks
    // while the other channel receives none
    bool routing_pass = is_ch0
        ? (ch0 > 0 && ch8 == 0)
        : (ch8 > 0 && ch0 == 0);

    printf("Routing and isolation: %s\n",
           routing_pass ? "PASS" : "FAIL");

    // TEST 5: Disable the selected channel
    bool disabled = select(mux, 0x00);

    generate_clocks();

    bool disable_pass = disabled && ch0 == 0 && ch8 == 0;

    printf("Channel disabled: %s\n",
           disable_pass ? "PASS" : "FAIL");
}

extern "C" void app_main() {

    // SETUP: I2C at 100 kHz
    i2c_master_bus_config_t cfg = {};
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = GPIO_NUM_21;
    cfg.scl_io_num = GPIO_NUM_22;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;

    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));

    // Add U1 at 0x70 and U2 at 0x71
    i2c_device_config_t dev = {};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.scl_speed_hz = 100000;

    dev.device_address = 0x70;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev, &u1));

    dev.device_address = 0x71;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev, &u2));

    // Set GPIO25 and GPIO26 to monitor SCL pulses
    gpio_config_t gpio = {};
    gpio.pin_bit_mask = (1ULL << 25) | (1ULL << 26);
    gpio.mode = GPIO_MODE_INPUT;
    gpio.intr_type = GPIO_INTR_NEGEDGE;

    ESP_ERROR_CHECK(gpio_config(&gpio));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));

    ESP_ERROR_CHECK(gpio_isr_handler_add(
        GPIO_NUM_25, count0, NULL));

    ESP_ERROR_CHECK(gpio_isr_handler_add(
        GPIO_NUM_26, count8, NULL));

    printf("\n=== BLOCK 1 VERIFICATION ===\n");
    printf("I2C speed configured: 100 kHz\n");

    // TEST 1: Check both multiplexer addresses
    bool found_u1 = probe(0x70);
    bool found_u2 = probe(0x71);

    printf("\nTEST 1: ADDRESS DETECTION\n");
    printf("U1 (0x70): %s\n", found_u1 ? "PASS" : "FAIL");
    printf("U2 (0x71): %s\n", found_u2 ? "PASS" : "FAIL");

    // TEST 2: Test CH0 on U1
    if (found_u1) {
        test_channel("U1 - CH0", u1, true);
    } else {
        printf("\nU1 - CH0: NOT TESTED\n");
    }

    // TEST 3: Test CH8 on U2
    if (found_u2) {
        test_channel("U2 - CH8", u2, false);
    } else {
        printf("\nU2 - CH8: NOT TESTED\n");
    }

    // Leave all channels disabled
    if (found_u1) select(u1, 0);
    if (found_u2) select(u2, 0);

    printf("\n=== VERIFICATION COMPLETE ===\n");
    // Keep both multiplexers operating continuously
    while (true) {
        // Enable U1 channel 0
        select(u1, 0x01);
        generate_clocks();

        // Disable U1
        select(u1, 0x00);

        // Enable U2 channel 0 (schematic CH8)
        select(u2, 0x01);
        generate_clocks();

        // Disable U2
        select(u2, 0x00);
    }
    
}
