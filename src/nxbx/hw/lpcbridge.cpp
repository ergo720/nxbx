// SPDX-License-Identifier: GPL-3.0-only
// SPDX-FileCopyrightText: 2026 ergo720


#include "lib86cpu.hpp"
#include "machine.hpp"
#include "lpcbridge.hpp"
#include "cpu.hpp"
#include "pci.hpp"
#include "acpi.hpp"
#include <cinttypes>
#include <cstring>

#define MODULE_NAME lpcbridge

#define GPIO_FIELD            0x80C0


/** Private device implementation **/
class lpcbridge::Impl
{
public:
	void init(machine *machine);
	void reset();
	void updateIoLogging() { updateIo(true); }
	template<bool log = false>
	uint8_t read8(uint32_t addr);
	template<bool log = false>
	void write8(uint32_t addr, const uint8_t value);
	template<bool log = false>
	uint16_t read16(uint32_t addr);
	template<bool log = false>
	void write16(uint32_t addr, const uint16_t value);

private:
	void updateIo(bool is_update);

	uint8_t m_field_pin;
	uint8_t *m_pci_conf;
	// connected devices
	machine *m_machine;
	acpi* m_acpi;
	cpu_t *m_lc86cpu;
	// registers
	const std::unordered_map<uint32_t, const std::string> m_regs_info = {
		{ ACPI_PM1_CNT, "ACPI_PM1_CNT" },
		{ ACPI_GPE0_STS, "ACPI_GPE0_STATUS" },
		{ ACPI_GPE0_EN, "ACPI_GPE0_ENABLE" },
		{ ACPI_GLOBAL_SMI_CNT, "ACPI_GLOBAL_SMI_CONTROL" },
		{ GPIO_FIELD, "GPIO_FIELD" },
	};
};

// Values dumped from a Retail 1.0 xbox
static constexpr uint32_t s_default_pci_configuration[] = {
	0x01B210DE,
	0x00B0000F,
	0x060100B2,
	0x00800000,
	0x00008001,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000050,
	0x00000000,
	0x00000000,
	0x00000000,
	0x20000000,
	0x00000440,
	0x0000FDDE,
	0x01410008,
	0x88880070,
	0x000000A0,
	0x00000000,
	0x00000400,
	0x00000B0C,
	0x00031000,
	0x0E065491,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x04000802,
	0x00000000,
	0x0000000F,
	0x48000000,
	0x00000080,
	0x00000000,
	0x811CED04,
	0x871CC707,
	0x00000000,
	0x01500044,
	0x00150004,
	0x00070001,
	0x02010000,
	0x00010F12,
	0x00000000,
	0x01208001,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x607C707E,
	0x7C7C7C78,
	0x00007F7C,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000000,
	0x00000F00,
	0x00000000,
	0x00000000,
	0x00000000,
};

template<bool log>
uint8_t lpcbridge::Impl::read8(uint32_t addr)
{
	uint8_t value;

	switch (addr)
	{
	case GPIO_FIELD: // bit 5 indicates the current TV display field (even/odd), other bits are unknown
		value = (++m_field_pin & 1) << 5;
		break;

	default:
		nxbx_fatal("Unhandled read at address 0x%" PRIX32, addr);
		value = 0;
	}

	if constexpr (log) {
		log_io_read();
	}

	return value;
}

template<bool log>
uint16_t lpcbridge::Impl::read16(uint32_t addr)
{
	uint8_t value;

	switch (addr)
	{
	case ACPI_PM1_CNT:
	case ACPI_GPE0_STS:
	case ACPI_GPE0_EN:
	case ACPI_GLOBAL_SMI_CNT:
		value = m_acpi->read16(addr);
		break;

	default:
		nxbx_fatal("Unhandled read at address 0x%" PRIX32, addr);
		value = 0;
	}

	if constexpr (log) {
		log_io_read();
	}

	return value;
}

template<bool log>
void lpcbridge::Impl::write8(uint32_t addr, const uint8_t value)
{
	if constexpr (log) {
		log_io_write();
	}

	switch (addr)
	{
	case GPIO_FIELD:
		// d3d writes 1 to this at startup, enables field reporting?
		break;

	default:
		nxbx_fatal("Unhandled write at address 0x%" PRIX32 " with value 0x%" PRIX32, addr, value);
	}
}

template<bool log>
void lpcbridge::Impl::write16(uint32_t addr, const uint16_t value)
{
	if constexpr (log) {
		log_io_write();
	}

	switch (addr)
	{
	case ACPI_PM1_CNT:
	case ACPI_GPE0_STS:
	case ACPI_GPE0_EN:
	case ACPI_GLOBAL_SMI_CNT:
		m_acpi->write16(addr, value);
		break;

	default:
		nxbx_fatal("Unhandled write at address 0x%" PRIX32 " with value 0x%" PRIX32, addr, value);
	}
}

void lpcbridge::Impl::updateIo(bool is_update)
{
	bool log = module_enabled();
	if (!LC86_SUCCESS(mem_init_region_io(m_lc86cpu, 0x8000, 0x100, true,
		{
			.fnr8 = log ? cpu_read<lpcbridge::Impl, uint8_t, &lpcbridge::Impl::read8<true>> : cpu_read<lpcbridge::Impl, uint8_t, &lpcbridge::Impl::read8<false>>,
			.fnr16 = log ? cpu_read<lpcbridge::Impl, uint16_t, &lpcbridge::Impl::read16<true>> : cpu_read<lpcbridge::Impl, uint16_t, &lpcbridge::Impl::read16<false>>,
			.fnw8 = log ? cpu_write<lpcbridge::Impl, uint8_t, &lpcbridge::Impl::write8<true>> : cpu_write<lpcbridge::Impl, uint8_t, &lpcbridge::Impl::write8<false>>,
			.fnw16 = log ? cpu_write<lpcbridge::Impl, uint16_t, &lpcbridge::Impl::write16<true>> : cpu_write<lpcbridge::Impl, uint16_t, &lpcbridge::Impl::write16<false>>,
		},
		this, is_update, is_update))) {
		throw std::runtime_error("Failed to update lpc bridge I/O ports");
	}
}

void lpcbridge::Impl::reset()
{
	m_field_pin = 0;
}

void lpcbridge::Impl::init(machine *machine)
{
	m_lc86cpu = machine->get86cpu();
	m_acpi = machine->getAcpi();
	m_pci_conf = machine->getPci()->getConfigurationPtr(0, 1, 0);
	std::memcpy(m_pci_conf, s_default_pci_configuration, sizeof(s_default_pci_configuration));
	updateIo(false);
	reset();
}

/** Public interface implementation **/
void lpcbridge::init(machine *machine)
{
	m_impl->init(machine);
}

void lpcbridge::reset()
{
	m_impl->reset();
}

void lpcbridge::updateIoLogging()
{
	m_impl->updateIoLogging();
}

lpcbridge::lpcbridge() : m_impl{std::make_unique<lpcbridge::Impl>()} {}
lpcbridge::~lpcbridge() {}
