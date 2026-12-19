#include "finger_inputs.h"

#include <stdbool.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_timer.h"

#include "config.h"

// GPIO pins for finger inputs
static const gpio_num_t s_finger_gpios[] = {
    GLOVE_FINGER_0_GPIO,
    GLOVE_FINGER_1_GPIO,
    GLOVE_FINGER_2_GPIO,
};

typedef struct {
    bool candidate_active;
    bool stable_active;
    int64_t candidate_since_us;
} finger_debounce_t;

static finger_debounce_t s_finger_debounce[3];
static uint8_t s_finger_states[3]; 
static portMUX_TYPE s_finger_states_mux = portMUX_INITIALIZER_UNLOCKED;

// Initializes the GPIO pins for finger inputs
void finger_gpio_init(void)
{
    // Configure GPIO pins for finger inputs
    const uint64_t pin_mask =
        (1ULL << GLOVE_FINGER_0_GPIO) |
        (1ULL << GLOVE_FINGER_1_GPIO) |
        (1ULL << GLOVE_FINGER_2_GPIO);
    gpio_config_t config = {
        .pin_bit_mask = pin_mask,               // Set the pin mask
        .mode = GPIO_MODE_INPUT,                // Set the GPIO mode to input
        .pull_up_en = GPIO_PULLUP_ENABLE,       // Enable pull-up resistors
        .pull_down_en = GPIO_PULLDOWN_DISABLE,  // Disable pull-down resistors
        .intr_type = GPIO_INTR_DISABLE,         // Disable interrupts
    };
    ESP_ERROR_CHECK(gpio_config(&config));

    // Gets the current timestamp
    int64_t now_us = esp_timer_get_time();
    
    // Initialize the debounce structures and finger states
    for (size_t i = 0; i < sizeof(s_finger_gpios) / sizeof(s_finger_gpios[0]); i++) {
        bool active = gpio_get_level(s_finger_gpios[i]) == 0;   // Active low logic for finger inputs
        s_finger_debounce[i].candidate_active = active;         // Set the candidate active state
        s_finger_debounce[i].stable_active = active;            // Set the stable active state
        s_finger_debounce[i].candidate_since_us = now_us;       // Set the initial debounce timer
        s_finger_states[i] = active ? 1 : 0;                    // Set the initial finger state
    }
}

// Task to handle finger input processing
void finger_gpio_task(void *arg)
{
    // Setup for the finger input processing task
    (void)arg;
    const int64_t debounce_us = GLOVE_FINGER_DEBOUNCE_MS * 1000;
    TickType_t sample_period = pdMS_TO_TICKS(GLOVE_FINGER_POLL_MS);
    if (sample_period == 0) {
        sample_period = 1;
    }

    // Main loop for processing finger inputs
    while (1) {

        int64_t now_us = esp_timer_get_time();

        // Process each finger input
        for (size_t i = 0; i < sizeof(s_finger_gpios) / sizeof(s_finger_gpios[0]); i++) {
            bool active = gpio_get_level(s_finger_gpios[i]) == 0;
            finger_debounce_t *debounce = &s_finger_debounce[i];

            // Check if the current active state differs from the candidate state
            if (active != debounce->candidate_active) {
                debounce->candidate_active = active;
                debounce->candidate_since_us = now_us;
            // Check if the candidate state has been stable for the debounce period
            } else if (active != debounce->stable_active &&
                       now_us - debounce->candidate_since_us >= debounce_us) {
                debounce->stable_active = active;
                taskENTER_CRITICAL(&s_finger_states_mux);
                s_finger_states[i] = active ? 1 : 0;    // Update the stable finger state
                taskEXIT_CRITICAL(&s_finger_states_mux);
            }
        }
        vTaskDelay(sample_period);
    }
}

// Retrieves the current states of the fingers
void get_finger_states(uint8_t states[3])
{
    taskENTER_CRITICAL(&s_finger_states_mux);
    memcpy(states, s_finger_states, sizeof(s_finger_states));   // Copy the stable finger states to the provided array
    taskEXIT_CRITICAL(&s_finger_states_mux);
}
