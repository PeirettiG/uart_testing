#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/drivers/uart.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>


/* 1000 msec = 1 sec */
#define SLEEP_TIME_MS 1000

/* STEP 10.1.1 - Define the size of the receive buffer */
#define RECEIVE_BUFF_SIZE 10

/* STEP 10.2 - Define the receiving timeout period */
#define RECEIVE_TIMEOUT 100


/* STEP 4.1 - Get the device pointer of the UART hardware */
const struct device *uart_dev = DEVICE_DT_GET(DT_NODELABEL(uart1));


/* The devicetree node identifier for the "led0" alias. */
#define LED0_NODE DT_ALIAS(led0)
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);


// Make Transfer buffer


// Make receive buffer
static uint8_t rx_buf[10] = {0}; //A buffer to store incoming UART data 


static void uart_cb(const struct device *dev, struct uart_event *evt, void *user_data)
{
	switch (evt->type) {
	
	//case UART_TX_DONE:
		// do something
		//break;

	//case UART_TX_ABORTED:
		// do something
		//break;
		
	case UART_RX_RDY:
		//Some data was received and receive timeout occurred 
        //(if RX timeout is enabled) or when the receive buffer is full
        
        // try Echoing message
        
        uart_tx(uart_dev, &evt->data.rx.buf[evt->data.rx.offset], evt->data.rx.len, SYS_FOREVER_MS);
        

        // do something
		break;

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




int main(void)
{
    k_msleep(2000);
    int ret;
    if (!device_is_ready(uart_dev)) {
        return 0;
    }

    bool led_state = true;

    float temp_setpoint = 70.0;
    float temp_processvalue = 70.0;

    printk("Line 89\r\n");

	if (!gpio_is_ready_dt(&led)) {
		return 0;
	}
    printk("Line 94\r\n");
	ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_ACTIVE);
	if (ret < 0) {
		return 0;
	}

    printk("Line 100\r\n");
    printk("uart dev name: %s\n", uart_dev->name);

    ret = uart_callback_set(uart_dev, uart_cb, NULL);
    printk("callback ret = %d\n", ret);
    printf("callback ret = %d\n", ret);
    if (ret) {
        return 1;
    }

    printk("Line 109\r\n");

    ret = gpio_pin_toggle_dt(&led);
		if (ret < 0) {
			return 0;
		}

    //const char *msg = "Hello from nRF52840 UART!\n";
    //uart_tx(uart_dev, (const uint8_t *)msg, strlen(msg), SYS_FOREVER_MS);

    static uint8_t tx_buf[] = {"Testing the transmission of UART via uart_tx\r\n"};
    ret = uart_tx(uart_dev, tx_buf, sizeof(tx_buf), SYS_FOREVER_MS);
    if (ret) {
        return 1;
    }

    //printk("printk shows up on COM12");


    ret = uart_rx_enable(uart_dev, rx_buf, sizeof(rx_buf), 100);
    if (ret) {
        return 1;
    }

    const char msg2[] = "UART DIRECT TEST\r\n";

    while (1) {
        ret = gpio_pin_toggle_dt(&led);
		if (ret < 0) {
			return 0;
		}

		led_state = !led_state;
		printf("LED state: %s\n", led_state ? "ON" : "OFF");
		k_msleep(SLEEP_TIME_MS);

        for (int i = 0; i < sizeof(msg2) - 1; i++) {
            //uart_poll_out(uart_dev, msg2[i]);
        }
        //ret = uart_tx(uart_dev, tx_buf, sizeof(tx_buf), SYS_FOREVER_MS);
    }
    


    /* Simple echo loop */
    //while (1) {
        //uint8_t c;
        //if (uart_poll_in(uart_dev, &c) == 0) {
            //uart_poll_out(uart_dev, c);
        //}
        //k_msleep(10);
    //}

}