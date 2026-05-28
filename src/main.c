#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/uart.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
// for sensors
#include <zephyr/drivers/sensor.h>
/* STEP 4 - Include the header file of the logger module */
#include <zephyr/logging/log.h>

/* STEP 5 - Register your code with the logger module */
LOG_MODULE_REGISTER(uart_testing,LOG_LEVEL_DBG);

/* Timing*/
/* 1000 msec = 1 sec */
#define SLEEP_TIME_MS       1000
/* Define the receiving timeout period*/
#define RECEIVE_TIMEOUT     100

/* ─── Buffer Sizes ───────────────────────────────────────── */
#define RECEIVE_BUFF_SIZE   10      // DMA-facing UART driver buffer — stays small
#define CMD_MAX_LEN         128     // Max length of one complete command line
#define MSG_QUEUE_DEPTH     8       // How many completed commands can queue up

/* ─── Message Sources ────────────────────────────────────── */
// Extend this enum as new sources come online (BLE sensors, etc.)
typedef enum {
    MSG_SOURCE_UART = 0,
    MSG_SOURCE_BLE_CENTRAL,         // placeholder for wall unit BLE RX
    MSG_SOURCE_BLE_PERIPHERAL,      // placeholder for remote sensor units
} msg_source_t;


/* ─── Message Struct ─────────────────────────────────────── */
typedef struct {
    msg_source_t source;
    uint8_t      data[CMD_MAX_LEN];
    uint8_t      len;
} cli_msg_t;

/* ─── Message Queue ──────────────────────────────────────── */
// K_MSGQ_DEFINE copies by value — cli_msg_t is sized conservatively
K_MSGQ_DEFINE(msg_queue, sizeof(cli_msg_t), MSG_QUEUE_DEPTH, 4);


/* Get the device pointer of the UART hardware */
const struct device *uart_dev = DEVICE_DT_GET(DT_NODELABEL(uart1));


/* The devicetree node identifier for the "led0" alias. */
#define LED0_NODE DT_ALIAS(led0)
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);

/* The devicetree node identifier for the relay gpios*/
// DT_NODELABEL() finds the node by its label in the overlay
#define RELAY_ENABLE DT_ALIAS(relayen)
#define RELAY_DISABLE DT_ALIAS(relaydis)


// GPIO_DT_SPEC_GET_BY_NAME() walks to the named -gpios property and builds a gpio_dt_spec struct describing that pin
static const struct gpio_dt_spec relay_enable = GPIO_DT_SPEC_GET(RELAY_ENABLE, gpios);
static const struct gpio_dt_spec relay_disable = GPIO_DT_SPEC_GET(RELAY_DISABLE, gpios);


/* ─── UART Buffers ───────────────────────────────────────── */
static uint8_t rx_buf[RECEIVE_BUFF_SIZE] = {0};     // Driver-facing DMA buffer
                                                    // A buffer to store incoming UART data                     
// Accumulation buffer — lives outside the callback but only touched there
// and in the queue push. Keep it static so it persists between RX_RDY events.
static uint8_t  acc_buf[CMD_MAX_LEN];
static uint8_t  acc_idx = 0;

/* ════════════════════════════════════════════════════════════
 *  COMMAND HANDLERS
 *  Add a new handler function + one entry in cmd_table[] below
 *  to register a new command. No other changes needed.
 * ════════════════════════════════════════════════════════════ */

static float temp_setpoint    = 70.0;
static float temp_processvalue = 70.0;

// Temperature sensor struct
const struct device *dev = DEVICE_DT_GET(DT_NODELABEL(dht));

struct sensor_value temp;
struct sensor_value hum;


// "set tempsetpoint <value>"
// this function sets the setpoint temperature value and prints the new setpoint to the debug console
static void cmd_set_tempsetpoint(const char *args)
{
    float val = strtof(args, NULL);
    if (val == 0.0f && args[0] != '0') {
        uart_tx(uart_dev, (uint8_t *)"ERR: invalid value\r\n", 20, SYS_FOREVER_MS);
        return;
    }
    temp_setpoint = val;
    static char resp[48];

    // Split float into whole and fractional parts for printing
    int spwhole = (int)temp_setpoint;
    int spfrac  = (int)((temp_setpoint - spwhole) * 10); 

    int  n = snprintf(resp, sizeof(resp), "Setpoint -> %d.%d F\r\n", spwhole, spfrac);
    uart_tx(uart_dev, (uint8_t *)resp, n, SYS_FOREVER_MS);

    LOG_INF("Temperature setpoint set to: %.1f", temp_setpoint);
}

// "get temp"
// this function reads the current temperature from the temp sensor
// then it prints both the process value and the setpoint value
static void cmd_get_temp(const char *args)
{
    sensor_sample_fetch(dev);
	sensor_channel_get(dev, SENSOR_CHAN_AMBIENT_TEMP, &temp);
	
    temp_processvalue = temp.val1 + temp.val2 * 0.000001;
    LOG_INF("Temperature Setpoint: %.1f", temp_setpoint);
    LOG_INF("Temperature Process Value: %.1f", temp_processvalue);
    LOG_INF("Sensor Temperature: %d. %d", temp.val1, temp.val2);
    
    static char resp[64];
        
    // Split float into whole and fractional parts for printing
    int spwhole = (int)temp_setpoint;
    int spfrac  = (int)((temp_setpoint - spwhole) * 10);   // one decimal place
    
    // Split float into whole and fractional parts for printing
    int pvwhole = (int)temp_processvalue;
    int pvfrac  = (int)((temp_processvalue - pvwhole) * 10);
    
    int n = snprintf(resp, sizeof(resp), 
                    "Setpoint: %d.%d F  PV: %d.%d F\r\n", spwhole, spfrac, pvwhole, pvfrac);
    
    // int  n = snprintf(resp, sizeof(resp),
    //                  "Setpoint: %f F  PV: %f F\r\n",
    //                  temp_setpoint, temp_processvalue);
    uart_tx(uart_dev, (uint8_t *)resp, n, SYS_FOREVER_MS);
}

// "help"
// this function prints out the list of available debug comands to the uart debug window
static void cmd_help(const char *args)
{
    const char *help =
        "Commands:\r\n"
        "  set tempsetpoint <f>  -- set temperature target\r\n"
        "  get temp              -- read current setpoint and PV\r\n"
        "  help                  -- this message\r\n"
        "  enableheat            -- enable heating\r\n"
        "  disableheat           -- disable heating\r\n";
    uart_tx(uart_dev, (uint8_t *)help, strlen(help), SYS_FOREVER_MS);
}

// This function enables heat by turning on the latching relay
static void cmd_enableheat()
{
    int ret;
    //ret = gpio_pin_set_dt(&relay_disable, 0);
    //ret = gpio_pin_set_dt(&relay_enable, 1);
    ret = gpio_pin_set_dt(&relay_enable,1);
    k_msleep(10);
    ret = gpio_pin_set_dt(&relay_enable, 0);
    
    const char *msg = "heating enabled\r\n";
    uart_tx(uart_dev, (uint8_t *)msg, strlen(msg), SYS_FOREVER_MS);

    LOG_INF("Heating enabled");
}


// This function disables heat by turning off the latching relay
static void cmd_disableheat()
{
    int ret;
    //ret = gpio_pin_set_dt(&relay_disable, 1);
    //ret = gpio_pin_set_dt(&relay_enable, 0);
    ret = gpio_pin_set_dt(&relay_disable,1);
    k_msleep(10);
    ret = gpio_pin_set_dt(&relay_disable, 0);
    
    const char *msg = "heating disabled\r\n";
    uart_tx(uart_dev, (uint8_t *)msg, strlen(msg), SYS_FOREVER_MS);

    LOG_INF("Heating disabled");
}

/* ─── Command Table ──────────────────────────────────────── */
// Each entry: { "command keyword", handler, "argument hint" }
// The dispatch loop matches the start of the received line to 'keyword'.
// args pointer passed to handler points to the remainder after the keyword + space.
typedef struct {
    const char *keyword;
    void (*handler)(const char *args);
} cmd_entry_t;

static const cmd_entry_t cmd_table[] = {
    { "set tempsetpoint", cmd_set_tempsetpoint },
    { "get temp",         cmd_get_temp         },
    { "help",             cmd_help             },
    { "enableheat",      cmd_enableheat       },
    { "disableheat",     cmd_disableheat       },
    // Add new commands here — nothing else needs to change
};

#define CMD_TABLE_LEN (sizeof(cmd_table) / sizeof(cmd_table[0]))

/* ════════════════════════════════════════════════════════════
 *  DISPATCH — called from main loop with a completed message
 * ════════════════════════════════════════════════════════════ */
static void dispatch(const cli_msg_t *msg)
{
    // Optional: log the source when BLE is added
    // printk("[src=%d] %s\n", msg->source, msg->data);

    for (int i = 0; i < CMD_TABLE_LEN; i++) {
        size_t klen = strlen(cmd_table[i].keyword);
        if (strncmp((const char *)msg->data, cmd_table[i].keyword, klen) == 0) {
            // Advance past keyword; skip one space if present
            const char *args = (const char *)msg->data + klen;
            if (*args == ' ') args++;
            cmd_table[i].handler(args);
            return;
        }
    }

    // No match
    char resp[CMD_MAX_LEN + 16];
    int  n = snprintf(resp, sizeof(resp), "Unknown command: %s\r\n", msg->data);
    uart_tx(uart_dev, (uint8_t *)resp, n, SYS_FOREVER_MS);
}

/* ════════════════════════════════════════════════════════════
 *  UART CALLBACK  (interrupt context — keep it short)
 * ════════════════════════════════════════════════════════════ */
static void uart_cb(const struct device *dev, struct uart_event *evt, void *user_data)
{
	switch (evt->type) {
	
	//case UART_TX_DONE:
		// do something
		//break;

	//case UART_TX_ABORTED:
		// do something
		//break;
		
	case UART_RX_RDY: {
        uint8_t *p   = evt->data.rx.buf + evt->data.rx.offset;
        size_t   len = evt->data.rx.len;

        for (size_t i = 0; i < len; i++) {
            uint8_t c = p[i];

            // Echo each character back so the terminal looks normal
            uart_tx(dev, &c, 1, SYS_FOREVER_MS);

            if (c == '\r' || c == '\n') {
                if (acc_idx == 0) break;            // ignore bare newlines
                
                const uint8_t crnl[] = "\r\n";
                uart_tx(dev, crnl, 2, SYS_FOREVER_MS);

                // Null-terminate and push to queue
                acc_buf[acc_idx] = '\0';

                cli_msg_t msg = {
                    .source = MSG_SOURCE_UART,
                    .len    = acc_idx,
                };
                memcpy(msg.data, acc_buf, acc_idx + 1);

                // k_msgq_put is ISR-safe; use K_NO_WAIT in callback context
                k_msgq_put(&msg_queue, &msg, K_NO_WAIT);

                // Echo newline to terminal, reset accumulator
                //const uint8_t crnl[] = "\r\n";
                //uart_tx(dev, crnl, 2, SYS_FOREVER_MS);
                acc_idx = 0;

            } else if (c == '\b' || c == 0x7F) {   // backspace / DEL
                if (acc_idx > 0) acc_idx--;

            } else {
                if (acc_idx < CMD_MAX_LEN - 1) {
                    acc_buf[acc_idx++] = c;
                }
                // silently drop if buffer would overflow
            }
        }
        break;
    }

	//case UART_RX_BUF_REQUEST:
		// do something
		//break;

	//case UART_RX_BUF_RELEASED:
		// do something
		//break;
		
	case UART_RX_DISABLED:
		uart_rx_enable(dev, rx_buf, sizeof rx_buf, RECEIVE_TIMEOUT);
		break;

	//case UART_RX_STOPPED:
		// do something
		//break;
		
	default:
		break;
	}
}


/* ════════════════════════════════════════════════════════════
 *  MAIN
 * ════════════════════════════════════════════════════════════ */
int main(void)
{
    k_msleep(2000);
    int ret;

    if (!device_is_ready(uart_dev)) return 0;
    if (!gpio_is_ready_dt(&led))    return 0;
    if (!gpio_is_ready_dt(&relay_enable))    return 0;
    if (!gpio_is_ready_dt(&relay_disable))    return 0;

    ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_ACTIVE);
    if (ret < 0) return 0;

    ret = uart_callback_set(uart_dev, uart_cb, NULL);
    if (ret) return 1;

    ret = gpio_pin_configure_dt(&relay_enable, GPIO_OUTPUT_ACTIVE);
    if (ret < 0) return 0;

    ret = gpio_pin_configure_dt(&relay_disable, GPIO_OUTPUT_ACTIVE);
    if (ret < 0) return 0;

    ret = gpio_pin_set_dt(&relay_disable, 0);
    if (ret < 0) return 0;
    ret = gpio_pin_set_dt(&relay_enable, 0);
    if (ret < 0) return 0;

    //gpio_pin_toggle_dt(&relay_disable);

    static const uint8_t tx_buf[] = "Thermostat CLI ready. Type 'help' for commands.\r\n";
    uart_tx(uart_dev, tx_buf, sizeof(tx_buf) - 1, SYS_FOREVER_MS);

    // Printf-like messages
    //LOG_INF("nRF Connect SDK Fundamentals");
    //LOG_INF("Exercise %d",5);    
    //LOG_DBG("A log message in debug level");
    //LOG_WRN("A log message in warning level!");
    //LOG_ERR("A log message in Error level!");

    cmd_disableheat();

    ret = uart_rx_enable(uart_dev, rx_buf, sizeof(rx_buf), RECEIVE_TIMEOUT);
    if (ret) return 1;

    cli_msg_t incoming;
    char resp[CMD_MAX_LEN];

    while (1) {
        // Block here until a complete command arrives from any source
        if (k_msgq_get(&msg_queue, &incoming, K_MSEC(SLEEP_TIME_MS)) == 0) {
            dispatch(&incoming);
        }

        // Heartbeat — blink LED, add other periodic work here
        gpio_pin_toggle_dt(&led);

        //sensor_sample_fetch(dev);
		//sensor_channel_get(dev, SENSOR_CHAN_AMBIENT_TEMP, &temp);
		//sensor_channel_get(dev, SENSOR_CHAN_HUMIDITY, &hum);

        //snprintf(resp, sizeof(resp), "Sensor Temperature: %d, %d \r\n", temp.val1, temp.val2);
        //uart_tx(uart_dev, resp, sizeof(resp) - 1, SYS_FOREVER_MS);
        //k_msleep(100);
        //snprintf(resp, sizeof(resp), "Sensor Humidity: %d \r\n", hum.val1);
        k_msleep(100);
        //uart_tx(uart_dev, resp, sizeof(resp) - 1, SYS_FOREVER_MS);
		//LOG_INF("Sensor Temperature: %d, %d", temp.val1, temp.val2);
		//LOG_INF("Sensor Humidity: %d, %d", hum.val1, hum.val2);
    }
}