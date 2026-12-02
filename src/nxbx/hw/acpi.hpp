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

#pragma once

#include <memory>

#define ACPI_PM1_CNT               0x8004
#define     SCI_EN                     0x01
#define ACPI_GPE0_STS              0x8020
#define     ACPI_GPE0_EXTSMI_STS       0x02
#define ACPI_GPE0_EN               0x8022
#define     ACPI_GPE0_EXTSMI_EN        0x02
#define ACPI_GLOBAL_SMI_CNT        0x8028
#define     GPE0_SMI_EN                0x01


class machine;

class acpi
{
public:
	acpi();
	~acpi();
	void init(machine *machine);
	void reset();
	void triggerInterrupt();
	uint16_t read16(uint32_t addr);
	void write16(uint32_t addr, const uint16_t value);

private:
	class Impl;
	std::unique_ptr<Impl> m_impl;
};
