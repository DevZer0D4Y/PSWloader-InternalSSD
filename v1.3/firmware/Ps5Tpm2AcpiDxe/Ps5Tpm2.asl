DefinitionBlock ("Ps5Tpm2.aml", "SSDT", 2, "PS5WIN", "PS5TPM2 ", 1)
{
    External (\_SB, DeviceObj)
    Scope (\_SB)
    {
        Device (TPM0)
        {
            Name (_HID, "MSFT0101")
            Name (_CID, "MSFT0101")
            Name (_STR, Unicode ("PS5 Software TPM 2.0"))
            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xFED40000, 0x00001000)
            })
        }
    }
}
