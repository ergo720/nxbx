/*
* SPDX-License-Identifier: GPL-3.0-only
*
* ergo720                Copyright (c) 2026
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


#include "machine.hpp"
#include "acpi.hpp"
#include "cpu.hpp"
#include <cinttypes>
#include <cassert>

#define MODULE_NAME lpcbridge

#define SCI_IRQ_NUM 12


/** Private device implementation **/
class acpi::Impl
{
public:
	void init(machine *machine);
	void reset();
	void triggerInterrupt();
	uint16_t read16(uint32_t addr);
	void write16(uint32_t addr, const uint16_t value);

private:
	uint16_t m_pm1_cnt;
	uint16_t m_gpe0_sts;
	uint16_t m_gpe0_en;
	uint16_t m_gpe0_smi_en;
	// connected devices
	machine *m_machine;
};

void acpi::Impl::triggerInterrupt()
{
	// NOTE: the xbox kernel always reroutes the SMI to the SCI interrupt and enables them, so we don't check ACPI_PM1_CNT and ACPI_GLOBAL_SMI_CNT here
	assert((m_pm1_cnt & SCI_EN) && (m_gpe0_smi_en & GPE0_SMI_EN));
	m_gpe0_sts |= ACPI_GPE0_EXTSMI_STS;
	m_machine->raise_irq(SCI_IRQ_NUM);
}

uint16_t acpi::Impl::read16(uint32_t addr)
{
	uint8_t value;

	switch (addr)
	{
	case ACPI_PM1_CNT:
		value = m_pm1_cnt & ~0xC000u; // clear reserved bits
		break;

	case ACPI_GPE0_STS:
		value = m_gpe0_sts;
		break;

	case ACPI_GPE0_EN:
		value = m_gpe0_en;
		break;

	case ACPI_GLOBAL_SMI_CNT:
		value = m_gpe0_smi_en;
		break;

	default:
		nxbx_fatal("Unhandled read at address 0x%" PRIX32, addr);
		value = 0;
	}

	return value;
}

void acpi::Impl::write16(uint32_t addr, const uint16_t value)
{
	switch (addr)
	{
	case ACPI_PM1_CNT:
		m_pm1_cnt = value;
		break;

	case ACPI_GPE0_STS:
		if (value & ACPI_GPE0_EXTSMI_STS) {
			m_gpe0_sts &= ~ACPI_GPE0_EXTSMI_STS;
			m_machine->lower_irq(SCI_IRQ_NUM);
		}
		break;

	case ACPI_GPE0_EN:
		m_gpe0_en = value;
		break;

	case ACPI_GLOBAL_SMI_CNT:
		m_gpe0_smi_en = value;
		break;

	default:
		nxbx_fatal("Unhandled write at address 0x%" PRIX32 " with value 0x%" PRIX32, addr, value);
	}
}

void acpi::Impl::reset()
{
	m_pm1_cnt = m_gpe0_sts = m_gpe0_en = m_gpe0_smi_en = 0;
}

void acpi::Impl::init(machine *machine)
{
	m_machine = machine;
	reset();
}

/** Public interface implementation **/
void acpi::init(machine *machine)
{
	m_impl->init(machine);
}

void acpi::reset()
{
	m_impl->reset();
}

void acpi::triggerInterrupt()
{
	m_impl->triggerInterrupt();
}

uint16_t acpi::read16(uint32_t addr)
{
	return m_impl->read16(addr);
}

void acpi::write16(uint32_t addr, const uint16_t value)
{
	m_impl->write16(addr, value);
}

acpi::acpi() : m_impl{std::make_unique<acpi::Impl>()} {}
acpi::~acpi() {}
