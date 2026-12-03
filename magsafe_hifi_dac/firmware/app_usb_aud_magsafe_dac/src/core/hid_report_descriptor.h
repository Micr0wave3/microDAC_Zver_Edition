// MagSafe hi-fi DAC rev 2.3: HID report descriptor for the five media buttons (firmware 3.0: six
// usages, the headset remote's voice-assistant key added).
// Structure follows lib_xua's own example (tests/xua_hw_tests/test_dfu, XMOS Public Licence v1).
//
// One report, no report ID, one byte: bit 0 Play/Pause, 1 Next, 2 Previous, 3 Vol+, 4 Vol-,
// 5 Voice Command, bits 6-7 padding. Bit order must match hid_buttons.h.
//
//   05 0C  Usage Page (Consumer)      09 01  Usage (Consumer Control)   A1 01  Collection (Application)
//   15 00  Logical Min (0)            25 01  Logical Max (1)
//   09 CD  Usage (Play/Pause)         09 B5  Usage (Scan Next Track)    09 B6  Usage (Scan Previous Track)
//   09 E9  Usage (Volume Increment)   09 EA  Usage (Volume Decrement)   09 CF  Usage (Voice Command)
//   75 01  Report Size (1)            95 06  Report Count (6)           81 02  Input (Data, Var, Abs)
//   25 00  Logical Max (0)            95 02  Report Count (2)           81 01  Input (Const)
//   C0     End Collection
#ifndef __hid_report_descriptor_h__
#define __hid_report_descriptor_h__

#include "xua_hid_report.h"

static const USB_HID_Short_Item_t hidCollectionApplication  = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_MAIN, HID_REPORT_ITEM_TAG_COLLECTION),
    .data = { 0x01, 0x00 } };
static const USB_HID_Short_Item_t hidCollectionEnd          = {
    .header = HID_REPORT_SET_HEADER(0, HID_REPORT_ITEM_TYPE_MAIN, HID_REPORT_ITEM_TAG_END_COLLECTION),
    .data = { 0x00, 0x00 } };
static const USB_HID_Short_Item_t hidInputConstArray        = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_MAIN, HID_REPORT_ITEM_TAG_INPUT),
    .data = { 0x01, 0x00 } };
static const USB_HID_Short_Item_t hidInputDataVar           = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_MAIN, HID_REPORT_ITEM_TAG_INPUT),
    .data = { 0x02, 0x00 } };
static const USB_HID_Short_Item_t hidLogicalMaximum0        = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_LOGICAL_MAXIMUM),
    .data = { 0x00, 0x00 } };
static const USB_HID_Short_Item_t hidLogicalMaximum1        = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_LOGICAL_MAXIMUM),
    .data = { 0x01, 0x00 } };
static const USB_HID_Short_Item_t hidLogicalMinimum0        = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_LOGICAL_MINIMUM),
    .data = { 0x00, 0x00 } };
static const USB_HID_Short_Item_t hidReportCount2           = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_REPORT_COUNT),
    .data = { 0x02, 0x00 } };
static const USB_HID_Short_Item_t hidReportCount6           = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_REPORT_COUNT),
    .data = { 0x06, 0x00 } };
static const USB_HID_Short_Item_t hidReportSize1            = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_REPORT_SIZE),
    .data = { 0x01, 0x00 } };
static const USB_HID_Short_Item_t hidUsageConsumerControl   = {
    .header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .data = { 0x01, 0x00 } };

/* The one report (ID 0 = report IDs not used) */
static const USB_HID_Report_Element_t hidReportPageConsumer = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_GLOBAL, HID_REPORT_ITEM_TAG_USAGE_PAGE),
    .item.data = { USB_HID_USAGE_PAGE_ID_CONSUMER, 0x00 },
    .location = HID_REPORT_SET_LOC( 0, 1, 0, 0 )      /* ID 0, 1 byte long */
};

/* One usage per button, byte 0, bit = HID_BIT_* in hid_buttons.h */
static USB_HID_Report_Element_t hidUsageByte0Bit0 = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .item.data = { 0xCD, 0x00 }, .location = HID_REPORT_SET_LOC(0, 0, 0, 0) };    /* Play/Pause */
static USB_HID_Report_Element_t hidUsageByte0Bit1 = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .item.data = { 0xB5, 0x00 }, .location = HID_REPORT_SET_LOC(0, 0, 0, 1) };    /* Scan Next Track */
static USB_HID_Report_Element_t hidUsageByte0Bit2 = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .item.data = { 0xB6, 0x00 }, .location = HID_REPORT_SET_LOC(0, 0, 0, 2) };    /* Scan Previous Track */
static USB_HID_Report_Element_t hidUsageByte0Bit3 = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .item.data = { 0xE9, 0x00 }, .location = HID_REPORT_SET_LOC(0, 0, 0, 3) };    /* Volume Increment */
static USB_HID_Report_Element_t hidUsageByte0Bit4 = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .item.data = { 0xEA, 0x00 }, .location = HID_REPORT_SET_LOC(0, 0, 0, 4) };    /* Volume Decrement */
static USB_HID_Report_Element_t hidUsageByte0Bit5 = {
    .item.header = HID_REPORT_SET_HEADER(1, HID_REPORT_ITEM_TYPE_LOCAL, HID_REPORT_ITEM_TAG_USAGE),
    .item.data = { 0xCF, 0x00 }, .location = HID_REPORT_SET_LOC(0, 0, 0, 5) };    /* Voice Command */

static USB_HID_Report_Element_t* const hidConfigurableElements[] = {
    &hidUsageByte0Bit0, &hidUsageByte0Bit1, &hidUsageByte0Bit2, &hidUsageByte0Bit3, &hidUsageByte0Bit4,
    &hidUsageByte0Bit5
};

static const USB_HID_Report_Element_t* const hidReports[] = {
    &hidReportPageConsumer
};

static const USB_HID_Short_Item_t* const hidReportDescriptorItems[] = {
    &(hidReportPageConsumer.item),
    &hidUsageConsumerControl,
    &hidCollectionApplication,
        &hidLogicalMinimum0,
        &hidLogicalMaximum1,
        &(hidUsageByte0Bit0.item),
        &(hidUsageByte0Bit1.item),
        &(hidUsageByte0Bit2.item),
        &(hidUsageByte0Bit3.item),
        &(hidUsageByte0Bit4.item),
        &(hidUsageByte0Bit5.item),
        &hidReportSize1,
        &hidReportCount6,
        &hidInputDataVar,
        &hidLogicalMaximum0,
        &hidReportCount2,
        &hidInputConstArray,
    &hidCollectionEnd
};

/* Must equal sizeof hidReports / sizeof hidReports[0] (XC has no designated-initialiser sizeof) */
#define HID_REPORT_COUNT ( 1 )

#endif // __hid_report_descriptor_h__
