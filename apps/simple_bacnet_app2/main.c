/*
 * simple_bacnet.c
 * 
 * created on: 04 May 2026
 * Author: Arti Kumari
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

#include "bacnet/bacdef.h"
#include "bacnet/iam.h"
#include "bacnet/rp.h"
#include "bacnet/apdu.h"
#include "bacnet/npdu.h"
#include "bacnet/bactext.h"
#include "bacnet/bacapp.h"
#include "bacnet/basic/services.h"
#include "bacnet/basic/object/device.h"
#include "bacnet/datalink/datalink.h"
#include "bacnet/datalink/dlenv.h"
#include "bacnet/basic/sys/mstimer.h"
#include "bacnet/basic/tsm/tsm.h"
#include "bacport.h"

static uint8_t Rx_Buf[MAX_MPDU] = { 0 };

static uint32_t Target_Device_ID = BACNET_MAX_INSTANCE;
static bool Device_Found = false;
static BACNET_ADDRESS Target_Address;

static uint8_t Request_Invoke_ID = 0;
static bool Read_Done = false;
static float Read_Value = 0.0f;
static bool Error_Detected = false;

static void
on_i_am(uint8_t *service_request, uint16_t service_len, BACNET_ADDRESS *src)
{
    uint32_t device_id;
    unsigned max_apdu;
    BACNET_ADDRESS addr;

    int segmentation;
    uint16_t vendor_id;

    int result = iam_decode_service_request(
        service_request, &device_id, &max_apdu, &segmentation, &vendor_id);

    if (result > 0) {
        printf("Device found: %u\n", device_id);

        bacnet_address_copy(&Target_Address, src);
        Target_Device_ID = device_id;
        Device_Found = true;
    }
}

/* on_read_property() */
static void on_read_property(
    uint8_t *service_request,
    uint16_t service_len,
    BACNET_ADDRESS *src,
    BACNET_CONFIRMED_SERVICE_ACK_DATA *service_data)
{
    BACNET_READ_PROPERTY_DATA data;
    BACNET_APPLICATION_DATA_VALUE value;
    int len;

    (void)src;
    (void)service_data;

    len = rp_ack_decode_service_request(service_request, service_len, &data);

    if (len > 0) {
        bacapp_decode_application_data(
            data.application_data, (uint8_t)data.application_data_len, &value);

        if (value.tag == BACNET_APPLICATION_TAG_REAL) {
            Read_Value = value.type.Real;
        } else if (value.tag == BACNET_APPLICATION_TAG_ENUMERATED) {
            Read_Value = (float)value.type.Enumerated;
        } else if (value.tag == BACNET_APPLICATION_TAG_BOOLEAN) {
            Read_Value = value.type.Boolean ? 1.0f : 0.0f;
        }else {
    printf("Unsupported value type\n");
}

        Read_Done = true;
    }
}

static void on_error(
    BACNET_ADDRESS *src,
    uint8_t invoke_id,
    BACNET_ERROR_CLASS error_class,
    BACNET_ERROR_CODE error_code)
{
    (void)src;
    (void)invoke_id;

    printf("BACnet error: %s - %s\n",
        bactext_error_class_name(error_class),
        bactext_error_code_name(error_code));
    Error_Detected = true;
}

static void on_abort(
    BACNET_ADDRESS *src, uint8_t invoke_id, uint8_t abort_reason, bool server)
{
    (void)src;
    (void)invoke_id;
    (void)server;

    printf("Transaction aborted: %s\n", bactext_abort_reason_name(abort_reason));
    Error_Detected = true;
}

/* Main function */

int main(void)
{
    struct mstimer timer;
    BACNET_ADDRESS broadcast;
    uint16_t pdu_len;
    BACNET_ADDRESS src = { 0 };

    printf("Setting up BACnet...\n");

    Device_Set_Object_Instance_Number(9999);

    apdu_set_unconfirmed_handler(
        SERVICE_UNCONFIRMED_I_AM, on_i_am);

    apdu_set_confirmed_ack_handler(
        SERVICE_CONFIRMED_READ_PROPERTY, on_read_property);

    apdu_set_error_handler(SERVICE_CONFIRMED_READ_PROPERTY, on_error); 

    apdu_set_abort_handler(on_abort); 

    dlenv_init();
    printf("Done \n\n");

    printf("Sending Who-Is...\n");
    datalink_get_broadcast_address(&broadcast);
    Send_WhoIs_To_Network(&broadcast, -1, -1);

    printf("Waiting for devices...\n\n");
    mstimer_set(&timer, 3000);

    while (!mstimer_expired(&timer)) {
        pdu_len = datalink_receive(&src, &Rx_Buf[0], MAX_MPDU, 100);
        if (pdu_len) {
            npdu_handler(&src, &Rx_Buf[0], pdu_len);
        }
        if (Device_Found) {
            break;
        }
    }

    if (!Device_Found) {
        printf("No device found...\n");
        return 1;
    }

    printf("Sending ReadProperty requests...\n");

    BACNET_OBJECT_TYPE types[] = { OBJECT_ANALOG_VALUE, OBJECT_ANALOG_VALUE,
                                   OBJECT_BINARY_VALUE, OBJECT_BINARY_VALUE,
                                   OBJECT_ANALOG_VALUE, OBJECT_ANALOG_VALUE,
                                   OBJECT_ANALOG_VALUE, OBJECT_ANALOG_VALUE };

    uint32_t instances[] = { 7, 8, 9, 10, 11, 12, 13, 14 };

    for (int i = 0; i < 8; i++) {
        Send_Read_Property_Request(
            Target_Device_ID, types[i], instances[i], PROP_PRESENT_VALUE,
            BACNET_ARRAY_ALL);
    }
   
    mstimer_set(&timer, 3000);

    while (!mstimer_expired(&timer)) {
        pdu_len = datalink_receive(&src, &Rx_Buf[0], MAX_MPDU, 100);
        if (pdu_len) {
            npdu_handler(&src, &Rx_Buf[0], pdu_len);
        }
        if (Read_Done || Error_Detected) {
            break;
        }
    }

    if (Read_Done) {
        printf("ReadProperty success: %.2f\n", Read_Value);
    } else {
        printf("ReadProperty failed\n");
    }

    datalink_cleanup();
    return 0;
}