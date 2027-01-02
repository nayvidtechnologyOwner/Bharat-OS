using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Timers
{
    public class Thejas32Timer : IDoubleWordPeripheral, IKnownSize
    {
        private const int ChannelCount = 3;
        private const ulong DefaultFrequency = 100000000;

        private readonly LimitTimer[] timers = new LimitTimer[ChannelCount];
        private readonly uint[] loadValues = new uint[ChannelCount];
        private readonly uint[] ctrlValues = new uint[ChannelCount];
        private readonly bool[] intStatus = new bool[ChannelCount];

        public GPIO IRQ0 { get; }
        public GPIO IRQ1 { get; }
        public GPIO IRQ2 { get; }

        public long Size => 0x100;

        public Thejas32Timer(IMachine machine)
        {
            IRQ0 = new GPIO();
            IRQ1 = new GPIO();
            IRQ2 = new GPIO();

            for (int i = 0; i < ChannelCount; i++)
            {
                int ch = i;
                timers[i] = new LimitTimer(machine.ClockSource, DefaultFrequency, this, $"timer{i}", limit: 0xFFFFFFFF, direction: Direction.Descending, enabled: false, workMode: WorkMode.Periodic, eventEnabled: true);
                timers[i].LimitReached += () => OnLimitReached(ch);
            }
        }

        private GPIO GetIrq(int ch)
        {
            switch (ch)
            {
                case 0: return IRQ0;
                case 1: return IRQ1;
                case 2: return IRQ2;
                default: return IRQ0;
            }
        }

        private void OnLimitReached(int ch)
        {
            if ((ctrlValues[ch] & 0x4u) != 0)
            {
                intStatus[ch] = true;
                GetIrq(ch).Set(true);
            }
        }

        public void Reset()
        {
            for (int i = 0; i < ChannelCount; i++)
            {
                timers[i].Reset();
                loadValues[i] = 0;
                ctrlValues[i] = 0;
                intStatus[i] = false;
                GetIrq(i).Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            int ch = (int)(offset / 0x14);
            long reg = offset % 0x14;
            if (ch < 0 || ch >= ChannelCount)
            {
                return 0;
            }

            switch (reg)
            {
                case 0x00: // LOAD
                    return loadValues[ch];
                case 0x04: // VALUE
                    return (uint)timers[ch].Value;
                case 0x08: // CTRL
                    return ctrlValues[ch];
                case 0x0C: // EOI (read clears interrupt)
                    intStatus[ch] = false;
                    GetIrq(ch).Set(false);
                    return 0;
                case 0x10: // STAT
                    return intStatus[ch] ? 1u : 0u;
                default:
                    return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            int ch = (int)(offset / 0x14);
            long reg = offset % 0x14;
            if (ch < 0 || ch >= ChannelCount)
            {
                return;
            }

            switch (reg)
            {
                case 0x00: // LOAD
                    loadValues[ch] = value;
                    timers[ch].Limit = value == 0 ? 1u : value;
                    timers[ch].Value = timers[ch].Limit;
                    break;
                case 0x08: // CTRL: bit0=ENABLE, bit1=PERIODIC, bit2=INTR_EN
                    ctrlValues[ch] = value;
                    bool en = (value & 0x1u) != 0;
                    bool periodic = (value & 0x2u) != 0;
                    bool irqEn = (value & 0x4u) != 0;
                    timers[ch].Mode = periodic ? WorkMode.Periodic : WorkMode.OneShot;
                    timers[ch].EventEnabled = irqEn;
                    if (!irqEn)
                    {
                        intStatus[ch] = false;
                        GetIrq(ch).Set(false);
                    }
                    timers[ch].Enabled = en;
                    break;
                default:
                    break;
            }
        }
    }
}

namespace Antmicro.Renode.Peripherals.GPIOPort
{
    public class Thejas32Gpio : BaseGPIOPort, IDoubleWordPeripheral, IKnownSize
    {
        private uint dirReg;
        private uint dataReg;

        public long Size => 0x41000;

        public Thejas32Gpio(IMachine machine) : base(machine, 16)
        {
        }

        public override void Reset()
        {
            base.Reset();
            dirReg = 0;
            dataReg = 0;
        }

        public uint ReadDoubleWord(long offset)
        {
            if (offset == 0x40000)
            {
                return dirReg;
            }
            if (offset >= 0 && offset < 0x40000)
            {
                uint mask = (uint)(offset >> 2) & 0xFFFFu;
                return dataReg & mask;
            }
            return 0;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if (offset == 0x40000)
            {
                dirReg = value & 0xFFFFu;
                return;
            }
            if (offset >= 0 && offset < 0x40000)
            {
                uint mask = (uint)(offset >> 2) & 0xFFFFu;
                dataReg = (dataReg & ~mask) | (value & mask);
                for (int i = 0; i < 16; i++)
                {
                    if ((mask & (1u << i)) != 0 && (dirReg & (1u << i)) != 0)
                    {
                        Connections[i].Set((dataReg & (1u << i)) != 0);
                    }
                }
            }
        }
    }
}

namespace Antmicro.Renode.Peripherals.PWM
{
    public class Thejas32Pwm : IDoubleWordPeripheral, IKnownSize
    {
        public const int ChannelCount = 8;
        public const long ChannelStride = 0x10;

        private readonly uint[] ctrl = new uint[ChannelCount];
        private readonly uint[] period = new uint[ChannelCount];
        private readonly uint[] duty = new uint[ChannelCount];
        private readonly uint[] enableCount = new uint[ChannelCount];
        private readonly uint[] disableCount = new uint[ChannelCount];
        private readonly GPIO[] outputs = new GPIO[ChannelCount];

        public GPIO Output0 => outputs[0];
        public GPIO Output1 => outputs[1];
        public GPIO Output2 => outputs[2];
        public GPIO Output3 => outputs[3];
        public GPIO Output4 => outputs[4];
        public GPIO Output5 => outputs[5];
        public GPIO Output6 => outputs[6];
        public GPIO Output7 => outputs[7];

        public uint TotalWrites { get; private set; }
        public uint InvalidAccessCount { get; private set; }

        public long Size => 0x1000;

        public Thejas32Pwm(IMachine machine)
        {
            for (int i = 0; i < ChannelCount; i++)
            {
                outputs[i] = new GPIO();
            }
        }

        public void Reset()
        {
            TotalWrites = 0;
            InvalidAccessCount = 0;
            for (int i = 0; i < ChannelCount; i++)
            {
                ctrl[i] = 0;
                period[i] = 0;
                duty[i] = 0;
                enableCount[i] = 0;
                disableCount[i] = 0;
                outputs[i].Set(false);
            }
        }

        public uint GetChannelControl(int ch) => IsValidChannel(ch) ? ctrl[ch] : 0u;
        public uint GetChannelPeriod(int ch) => IsValidChannel(ch) ? period[ch] : 0u;
        public uint GetChannelDuty(int ch) => IsValidChannel(ch) ? duty[ch] : 0u;
        public uint GetChannelEnableCount(int ch) => IsValidChannel(ch) ? enableCount[ch] : 0u;
        public uint GetChannelDisableCount(int ch) => IsValidChannel(ch) ? disableCount[ch] : 0u;

        public bool IsChannelEnabled(int ch)
        {
            return IsValidChannel(ch) && (ctrl[ch] & 0x1u) != 0;
        }

        public bool IsChannelOutputActive(int ch)
        {
            return IsChannelEnabled(ch) && period[ch] > 0 && duty[ch] > 0;
        }

        public uint GetChannelDutyPercent(int ch)
        {
            if (!IsValidChannel(ch) || period[ch] == 0)
            {
                return 0u;
            }
            return (uint)(((ulong)duty[ch] * 100UL) / period[ch]);
        }

        public string DumpChannelState(int ch)
        {
            if (!IsValidChannel(ch))
            {
                return $"ch{ch}: INVALID";
            }
            return $"ch{ch}: ctrl=0x{ctrl[ch]:X} enabled={IsChannelEnabled(ch)} output_active={IsChannelOutputActive(ch)} period={period[ch]} duty={duty[ch]} duty_pct={GetChannelDutyPercent(ch)}% en_cnt={enableCount[ch]} dis_cnt={disableCount[ch]}";
        }

        public string DumpState()
        {
            var sb = new System.Text.StringBuilder();
            sb.Append($"PWM total_writes={TotalWrites} invalid_accesses={InvalidAccessCount}");
            for (int i = 0; i < ChannelCount; i++)
            {
                if (ctrl[i] != 0 || period[i] != 0 || duty[i] != 0 || enableCount[i] != 0 || disableCount[i] != 0)
                {
                    sb.Append(" | ").Append(DumpChannelState(i));
                }
            }
            return sb.ToString();
        }

        private static bool IsValidChannel(int ch)
        {
            return ch >= 0 && ch < ChannelCount;
        }

        private void UpdateOutput(int ch)
        {
            outputs[ch].Set(IsChannelOutputActive(ch));
        }

        public uint ReadDoubleWord(long offset)
        {
            if (offset < 0 || offset >= ChannelCount * ChannelStride || (offset & 0x3) != 0)
            {
                InvalidAccessCount++;
                this.Log(LogLevel.Warning, "PWM invalid read at offset 0x{0:X}", offset);
                return 0u;
            }

            int ch = (int)(offset / ChannelStride);
            long reg = offset % ChannelStride;

            switch (reg)
            {
                case 0x00: // CTRL
                    return ctrl[ch];
                case 0x04: // PERIOD
                    return period[ch];
                case 0x08: // DUTY
                    return duty[ch];
                default:
                    InvalidAccessCount++;
                    this.Log(LogLevel.Warning, "PWM invalid register read ch{0} offset 0x{1:X}", ch, reg);
                    return 0u;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if (offset < 0 || offset >= ChannelCount * ChannelStride || (offset & 0x3) != 0)
            {
                InvalidAccessCount++;
                this.Log(LogLevel.Warning, "PWM invalid write at offset 0x{0:X} val=0x{1:X}", offset, value);
                return;
            }

            int ch = (int)(offset / ChannelStride);
            long reg = offset % ChannelStride;
            TotalWrites++;

            switch (reg)
            {
                case 0x00: // CTRL: bit 0 = ENABLE
                {
                    bool wasEnabled = (ctrl[ch] & 0x1u) != 0;
                    ctrl[ch] = value;
                    bool nowEnabled = (ctrl[ch] & 0x1u) != 0;
                    if (!wasEnabled && nowEnabled)
                    {
                        enableCount[ch]++;
                        this.Log(LogLevel.Info, "PWM ch{0} ENABLED (ctrl=0x{1:X}, period={2}, duty={3}, duty_pct={4}%)",
                            ch, ctrl[ch], period[ch], duty[ch], GetChannelDutyPercent(ch));
                    }
                    else if (wasEnabled && !nowEnabled)
                    {
                        disableCount[ch]++;
                        this.Log(LogLevel.Info, "PWM ch{0} DISABLED (ctrl=0x{1:X}, period={2}, duty={3}, duty_pct={4}%)",
                            ch, ctrl[ch], period[ch], duty[ch], GetChannelDutyPercent(ch));
                    }
                    UpdateOutput(ch);
                    break;
                }
                case 0x04: // PERIOD
                {
                    if (period[ch] != value)
                    {
                        period[ch] = value;
                        this.Log(LogLevel.Info, "PWM ch{0} PERIOD={1}", ch, value);
                    }
                    UpdateOutput(ch);
                    break;
                }
                case 0x08: // DUTY
                {
                    if (duty[ch] != value)
                    {
                        duty[ch] = value;
                        this.Log(LogLevel.Info, "PWM ch{0} DUTY={1} (duty_pct={2}%)",
                            ch, value, GetChannelDutyPercent(ch));
                    }
                    UpdateOutput(ch);
                    break;
                }
                default:
                    InvalidAccessCount++;
                    this.Log(LogLevel.Warning, "PWM invalid register write ch{0} offset 0x{1:X} val=0x{2:X}", ch, reg, value);
                    break;
            }
        }
    }
}

