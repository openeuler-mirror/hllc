# Release Notes

## Change History

| Version| Date| Description|
| --- | --- |---|
| 01| 2026-12-30 | This is the first official release.|

## Version Mapping

### Product Version

[**Table 1** Product version information](#product-version-information) lists the product version information.

**Table 1** Product version information<a id="product-version-information"></a>

|Item|Content|
|--|--|
|Product Name|Kunpeng BoostKit|
|Product Version|26.3.0|
|Software Name|HLC|
|Software Version|V1.2|

### Software Versions

[**Table 2** Software versions](#software-versions) lists the software versions.

**Table 2** Software versions<a id="software-versions"></a>

|Software|Version|
|--|--|
|BoostKit-HLC-1.1.RC1.aarch64.rpm|V1.2|
|BoostKit-HLCperf-1.1.RC1.aarch64.rpm|V1.2|

### Hardware Versions

[**Table 3** Hardware versions](#hardware-versions) lists the hardware versions.

**Table 3** Hardware versions<a id="hardware-versions"></a>

|Item|Configuration|
|--|--|
|CPU|Kunpeng 950 processor|
|Memory|No strong dependency|
|Drive|No strong dependency|

### Product Version Mapping

[**Table 4** Product version mapping](#product-version-mapping) lists the product version mapping.

**Table 4** Product version mapping<a id="product-version-mapping"></a>

|Software|Version|How to Obtain|
|--|--|--|
|Kernel|6.6.0-145.3.34.165.oe2403sp3|Released with the latest openEuler 24.03 LTS SP3 version and installed via `yum install`.|
|UMDK|25.12.0-B138.oe2403sp3|Obtain it from the release of the matching version.|
|OBMM|1.0-3.oe2403sp3|Obtain it from the release of the matching version.|
|libummu|1.0.4-1.oe2403sp3|Obtain it from the release of the matching version.|
|libcdma|1.0.4-4.oe2403sp3|Obtain it from the release of the matching version.|
|ubutils|1.0.2-7.oe2403sp3|Obtain it from the release of the matching version.|
|ubctl|1.0.3-5.oe2403sp3|Obtain it from the release of the matching version.|
|ubs-engine|1.0.1-1.oe2403sp3|Obtain it from the release of the matching version.|
|ubs-engine-client|1.0.1-1.oe2403sp3|Obtain it from the release of the matching version.|
|ubs-comm-lib|1.0.0-32.oe2403sp3|Obtain it from the release of the matching version.|
|ubs-mem-shmem|1.0.0-14.oe2403sp3|Obtain it from the release of the matching version.|
|UBM|2.10.RC1-1|Obtain it from the release of the matching version.|
|UBE|2.10.0-openeuler24.03|Obtain it from the release of the matching version.|
|BIOS|Kunpeng Board 2.16.0.1.B001|Obtain it from the release of the matching version.|

### Virus Scan Result

The software package has been scanned by antivirus software. No risk is found. For details, see [**Table 5** Virus scan results](#virus-scan-results).

**Table 5** Virus scan results<a id="virus-scan-results"></a>

|Antivirus Software|Antivirus Software Version|Virus Library Version|Scan Time|Scan Result|
|--|--|--|--|--|
|QiAnXin|8.0.5.5260|2026-09-14 08:00:00.0|2026-09-15 22:17:56|OK|
|Bitdefender|7.5.1.200224|7.101487|2026-09-15 22:17:56|OK|
|Kaspersky|12.0.0.6672|2026-09-15 10:12:00|2026-09-15 22:17:56|OK|

## Important Notes

For details, see [HLC Feature Guide](./feature_guide.md).

## V1.2 Change Description

### Feature Updates

**New Features**

|Feature|Description|
|--|--|
|Custom configuration file support|Supports reading the specified configuration file through environment variables during HLC startup.|
|Discrete port configuration|Supports the configuration of multiple HLC hijacking port ranges.|
|Data dump|Supports packet dump in a PCAP-compatible format for upper-layer application latency analysis.|
|Support for the fork interface|Supports independent HLC acceleration for parent and child processes.|

**Modified Features**

None

**Removed Features**

None

### Resolved Issues

None

### Known Issues

None

## V1.1 Change Description

### Feature Updates

**New Features**

|Feature|Description|
|--|--|
|Socket hijacking in TCP and UDP scenarios|HLC constructs reliable transmission links on top of underlying UB shared memory. It provides external TCP and UDP interface capabilities as a binary shared library (.so), accompanied by a dedicated HLC test tool.|

**Modified Features**

None

**Removed Features**

None

### Resolved Issues

None

### Known Issues

None

## Related Documentation

|Document Name|Description|
|--|--|
|API Reference|Describes the HLC interfaces.|
|Installation Guide|Describes how to install and deploy HLC.|
|Quick Start|Describes how to quickly deploy and verify HLC.|
|Configuration Guide|Provides HLC configuration suggestions.|
|Release Notes|Provides the HLC version release information.|
|FAQ|Provides solutions to frequently asked questions (FAQs) about using HLC.|

## Change History

|Version|Date|Description|
|--|--|--|
|01|2026-12-30|This is the first official release.|
