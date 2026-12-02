/*
* SPDX-License-Identifier: GPL-3.0-only
*
* ergo720                Copyright (c) 2024
* Halfix devs            Copyright (c) 2020
*
*  This program is free software: you can redistribute it and/or modify it under the terms of the
*  GNU General Public License as published by the Free Software Foundation, version 3.
*
*  This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
*  without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
*  See the GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License along with this program.
*  If not, see <https://www.gnu.org/licenses/>.
*/

#include "lib86cpu.hpp"
#include "machine.hpp"
#include "pci.hpp"
#include "cpu.hpp"
#include "host.hpp"
#include <cstring>
#include <cinttypes>
#include <unordered_set>

#define MODULE_NAME pci

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA 0xCFC


/** Private device implementation **/
class pci::Impl
{
public:
	void init(machine *machine);
	void reset();
	void updateIoLogging() { updateIo(true); }
	template<bool log = false>
	uint8_t read8(uint32_t addr);
	template<bool log = false>
	uint16_t read16(uint32_t addr);
	template<bool log = false>
	uint32_t read32(uint32_t addr);
	template<bool log = false>
	void write8(uint32_t addr, const uint8_t value);
	template<bool log = false>
	void write16(uint32_t addr, const uint16_t value);
	template<bool log = false>
	void write32(uint32_t addr, const uint32_t value);
	uint8_t *getConfigurationPtr(uint32_t bus, uint32_t device, uint32_t function);

private:
	void updateIo(bool is_update);
	void createDevice(uint32_t bus, uint32_t device, uint32_t function);

	/// ignore: m_configuration_address_spaces
	uint32_t m_configuration_address_register;
	// Whether to generate a configuration cycle or not
	int m_configuration_cycle;
	// Device configuration address space and write callbacks
	std::unordered_map<uint32_t, std::unique_ptr<uint8_t[]>> m_configuration_address_spaces;
	std::unordered_set<uint32_t> m_configuration_modification;
	// connected devices
	cpu_t *m_lc86cpu;
	// registers
	const std::unordered_map<uint32_t, const std::string> m_regs_info = {
		{ PCI_CONFIG_ADDRESS, "CONFIGURATION_ADDRESS" },
		{ PCI_CONFIG_DATA, "CONFIGURATION_DATA" },
	};
};

template<bool log>
void pci::Impl::write8(uint32_t addr, const uint8_t value)
{
	if constexpr (log) {
		log_io_write();
	}

	int offset = addr & 3;
	switch (addr & ~3)
	{
	case PCI_CONFIG_ADDRESS: // PCI Configuration Address Register
		offset *= 8;

		m_configuration_address_register &= ~(0xFF << offset);
		m_configuration_address_register |= value << offset;

		if (m_configuration_address_register & 0x7F000003) {
			logger_en(info, "Setting reserved bits of configuration address register");
		}
		m_configuration_address_register &= ~0x7F000003;
		m_configuration_cycle = m_configuration_address_register >> 31;
		break;

	case PCI_CONFIG_DATA: // PCI Configuration Data Register
		if (m_configuration_cycle) {
			int bus = (m_configuration_address_register >> 16) & 0xFF;
			int device = (m_configuration_address_register >> 11) & 0x1F;
			int function = (m_configuration_address_register >> 8) & 7;
			int bdf = (bus << 8) | (device << 3) | function;
			int offset = (m_configuration_address_register & 0xFC) | (addr & 3);

			const auto it = m_configuration_modification.find(bdf);
			if (it == m_configuration_modification.end()) {
				return;
			}
			uint8_t *arr = m_configuration_address_spaces.find(bdf)->second.get(); // can't fail if above succeeded
			arr[offset] = value;
		}
		break;

	default:
		nxbx_fatal("Write to unknown register - 0x%" PRIX32, addr);
	}
}

template<bool log>
uint8_t pci::Impl::read8(uint32_t addr)
{
	int offset = addr & 3;
	uint32_t value = -1;
	switch (addr & ~3)
	{
	case PCI_CONFIG_ADDRESS: // PCI Status Register
		value = m_configuration_address_register >> (offset * 8) & 0xFF;
		break;

	case PCI_CONFIG_DATA: { // TODO: Type 0 / Type 1 configuration cycles
		if (m_configuration_cycle) {
			int bus = m_configuration_address_register >> 16 & 0xFF;
			int device = (m_configuration_address_register >> 11) & 0x1F;
			int function = (m_configuration_address_register >> 8) & 7;
			int offset = m_configuration_address_register & 0xFC;

			const auto it = m_configuration_address_spaces.find((bus << 8) | (device << 3) | function);
			if (it == m_configuration_address_spaces.end()) {
				value = -1;
			}
			else {
				value = it->second[offset | (addr & 3)];
			}
			//status_register = ~value & 0x80000000; // ~(uint8_t value) & 0x80000000 == 0x80000000 and ~(-1) & 0x80000000 == 0
		}
		break;
	}

	default:
		nxbx_fatal("Read from unknown register - 0x%" PRIX32, addr);
		return value;
	}

	if constexpr (log) {
		log_io_read();
	}

	return value;
}

// XXX - provide native 16-bit and 32-bit functions instead of just wrapping around the 8-bit versions.
// Although the PCI spec says that all ports are "Dword-sized," the BochS BIOS reads fractions of registers.

template<bool log>
uint16_t pci::Impl::read16(uint32_t addr)
{
	uint16_t value = read8(addr);
	value |= ((uint16_t)read8(addr + 1) << 8);

	if constexpr (log) {
		log_io_read();
	}

	return value;
}

template<bool log>
uint32_t pci::Impl::read32(uint32_t addr)
{
	uint32_t value = read8(addr);
	value |= ((uint32_t)read8(addr + 1) << 8);
	value |= ((uint32_t)read8(addr + 2) << 16);
	value |= ((uint32_t)read8(addr + 3) << 24);

	if constexpr (log) {
		log_io_read();
	}

	return value;
}

template<bool log>
void pci::Impl::write16(uint32_t addr, const uint16_t value)
{
	if constexpr (log) {
		log_io_write();
	}

	write8(addr, value & 0xFF);
	write8(addr + 1, value >> 8 & 0xFF);
}

template<bool log>
void pci::Impl::write32(uint32_t addr, const uint32_t value)
{
	if constexpr (log) {
		log_io_write();
	}

	write8(addr, value & 0xFF);
	write8(addr + 1, value >> 8 & 0xFF);
	write8(addr + 2, value >> 16 & 0xFF);
	write8(addr + 3, value >> 24 & 0xFF);
}

void pci::Impl::createDevice(uint32_t bus, uint32_t device, uint32_t function)
{
	if (bus > 1) {
		throw std::runtime_error(lv2str_arg(highest, "Unsupported bus id=%" PRIu32, bus));
	}
	if (device > 31) {
		throw std::runtime_error(lv2str_arg(highest, "Unsupported device id=%" PRIu32, device));
	}
	if (function > 7) {
		throw std::runtime_error(lv2str_arg(highest, "Unsupported function id=%" PRIu32, function));
	}

	int bdf = (bus << 8) | (device << 3) | function;
	m_configuration_modification.emplace(bdf);
	logger_en(info, "Registering device at bus=%" PRIu32 " device=%" PRIu32 " function=%" PRIu32, bus, device, function);

	m_configuration_address_spaces[bdf] = std::make_unique<uint8_t[]>(256);
}

uint8_t *pci::Impl::getConfigurationPtr(uint32_t bus, uint32_t device, uint32_t function)
{
	if (bus > 1) {
		throw std::runtime_error(lv2str_arg(highest, "Unsupported bus id=%" PRIu32, bus));
	}
	if (device > 31) {
		throw std::runtime_error(lv2str_arg(highest, "Unsupported device id=%" PRIu32, device));
	}
	if (function > 7) {
		throw std::runtime_error(lv2str_arg(highest, "Unsupported function id=%" PRIu32, function));
	}

	return (m_configuration_address_spaces[(bus << 8) | (device << 3) | function]).get();
}

void pci::Impl::updateIo(bool is_update)
{
	bool log = module_enabled();
	if (!LC86_SUCCESS(mem_init_region_io(m_lc86cpu, 0xCF8, 8, true,
		{
			.fnr8 = log ? cpu_read<pci::Impl, uint8_t, &pci::Impl::read8<true>> : cpu_read<pci::Impl, uint8_t, &pci::Impl::read8<false>>,
			.fnr16 = log ? cpu_read<pci::Impl, uint16_t, &pci::Impl::read16<true>> : cpu_read<pci::Impl, uint16_t, &pci::Impl::read16<false>>,
			.fnr32 = log ? cpu_read<pci::Impl, uint32_t, &pci::Impl::read32<true>> : cpu_read<pci::Impl, uint32_t, &pci::Impl::read32<false>>,
			.fnw8 = log ? cpu_write<pci::Impl, uint8_t, &pci::Impl::write8<true>> : cpu_write<pci::Impl, uint8_t, &pci::Impl::write8<false>>,
			.fnw16 = log ? cpu_write<pci::Impl, uint16_t, &pci::Impl::write16<true>> : cpu_write<pci::Impl, uint16_t, &pci::Impl::write16<false>>,
			.fnw32 = log ? cpu_write<pci::Impl, uint32_t, &pci::Impl::write32<true>> : cpu_write<pci::Impl, uint32_t, &pci::Impl::write32<false>>
		},
		this, is_update, is_update))) {
		throw std::runtime_error(lv2str(highest, "Failed to update io ports"));
	}
}

void pci::Impl::reset()
{
	m_configuration_address_register = 0;
	m_configuration_cycle = 0;

	m_configuration_address_spaces.clear();
	m_configuration_modification.clear();
}

void pci::Impl::init(machine *machine)
{
	m_lc86cpu = machine->get86cpu();
	updateIo(false);
	reset();
	createDevice(0, 0, 0); // host bridge
	createDevice(0, 1, 0); // LPC bridge
	createDevice(1, 0, 0); // GPU
}

/** Public interface implementation **/
void pci::init(machine *machine)
{
	m_impl->init(machine);
}

void pci::reset()
{
	m_impl->reset();
}

void pci::updateIoLogging()
{
	m_impl->updateIoLogging();
}

uint8_t *pci::getConfigurationPtr(uint32_t bus, uint32_t device, uint32_t function)
{
	return m_impl->getConfigurationPtr(bus, device, function);
}

pci::pci() : m_impl{std::make_unique<pci::Impl>()} {}
pci::~pci() {}
