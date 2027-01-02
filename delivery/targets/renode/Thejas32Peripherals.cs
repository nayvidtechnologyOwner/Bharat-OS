using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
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

namespace Antmicro.Renode.Peripherals.I2C
{
    public interface IThejas32I2cDevice : II2CPeripheral
    {
        bool Present { get; set; }
        bool ForceAddressNack { get; set; }
        bool ForceDataNack { get; set; }
        bool ForceStuckBus { get; set; }
        uint TransferDelayReads { get; set; }
        void OnTransactionStart(bool isRead);
        bool WriteByte(byte value);
        byte ReadByte(bool masterAck);
        void OnTransactionStop();
        string DumpState();
    }

    public class Thejas32EnvSensor : IThejas32I2cDevice
    {
        private readonly byte[] sampleBytes = new byte[4];
        private int readIndex;

        public bool Present { get; set; } = true;
        public bool ForceAddressNack { get; set; }
        public bool ForceDataNack { get; set; }
        public bool ForceStuckBus { get; set; }
        public uint TransferDelayReads { get; set; }

        public uint ReadTransactions { get; private set; }
        public uint WriteTransactions { get; private set; }
        public uint BytesRead { get; private set; }
        public uint BytesWritten { get; private set; }

        public Thejas32EnvSensor()
        {
            Reset();
        }

        public void Reset()
        {
            // Deterministic synthetic fixture distinct from APP_002 fallback (250, 450):
            // raw[0]=0x03 -> temp_x10=253 (25.3 C), raw[2]=0x0A -> hum_x10=460 (46.0 %)
            sampleBytes[0] = 0x03;
            sampleBytes[1] = 0x12;
            sampleBytes[2] = 0x0A;
            sampleBytes[3] = 0x34;
            readIndex = 0;
            Present = true;
            ForceAddressNack = false;
            ForceDataNack = false;
            ForceStuckBus = false;
            TransferDelayReads = 0;
            ReadTransactions = 0;
            WriteTransactions = 0;
            BytesRead = 0;
            BytesWritten = 0;
        }

        public void SetSampleBytes(byte b0, byte b1, byte b2, byte b3)
        {
            sampleBytes[0] = b0;
            sampleBytes[1] = b1;
            sampleBytes[2] = b2;
            sampleBytes[3] = b3;
        }

        public void SetTemperatureHumidityFixture(int tempTenthsC, int humidityTenthsPct)
        {
            int tDelta = tempTenthsC - 250;
            if (tDelta < 0) tDelta = 0;
            if (tDelta > 15) tDelta = 15;
            int hDelta = humidityTenthsPct - 450;
            if (hDelta < 0) hDelta = 0;
            if (hDelta > 31) hDelta = 31;
            sampleBytes[0] = (byte)(tDelta & 0x0F);
            sampleBytes[2] = (byte)(hDelta & 0x1F);
        }

        public void OnTransactionStart(bool isRead)
        {
            readIndex = 0;
            if (isRead)
            {
                ReadTransactions++;
            }
            else
            {
                WriteTransactions++;
            }
        }

        public bool WriteByte(byte value)
        {
            BytesWritten++;
            return !ForceDataNack;
        }

        public byte ReadByte(bool masterAck)
        {
            byte val = sampleBytes[readIndex % sampleBytes.Length];
            readIndex++;
            BytesRead++;
            return val;
        }

        public void OnTransactionStop()
        {
            readIndex = 0;
        }

        public void Write(byte[] data)
        {
            if (data == null) return;
            OnTransactionStart(false);
            foreach (byte b in data)
            {
                WriteByte(b);
            }
        }

        public byte[] Read(int count)
        {
            OnTransactionStart(true);
            var result = new byte[count];
            for (int i = 0; i < count; i++)
            {
                result[i] = ReadByte(i + 1 < count);
            }
            return result;
        }

        public void FinishTransmission()
        {
            OnTransactionStop();
        }

        public string DumpState()
        {
            return $"EnvSensor present={Present} addr_nack={ForceAddressNack} data_nack={ForceDataNack} stuck={ForceStuckBus} delay={TransferDelayReads} rd_txns={ReadTransactions} wr_txns={WriteTransactions} bytes_rd={BytesRead} bytes_wr={BytesWritten} fixture=[0x{sampleBytes[0]:X2},0x{sampleBytes[1]:X2},0x{sampleBytes[2]:X2},0x{sampleBytes[3]:X2}]";
        }
    }

    public class Thejas32I2c : SimpleContainer<II2CPeripheral>, IDoubleWordPeripheral, IKnownSize
    {
        private const long RegPrerLo = 0x00;
        private const long RegPrerHi = 0x04;
        private const long RegCtr = 0x08;
        private const long RegTxrRxr = 0x0C;
        private const long RegCrSr = 0x10;

        private const uint CtrEn = 0x80u;
        private const uint CtrIen = 0x40u;

        private const uint CrSta = 0x80u;
        private const uint CrSto = 0x40u;
        private const uint CrRd = 0x20u;
        private const uint CrWr = 0x10u;
        private const uint CrNack = 0x08u;
        private const uint CrIack = 0x01u;

        private const uint SrRxAck = 0x80u;
        private const uint SrBusy = 0x40u;
        private const uint SrAl = 0x20u;
        private const uint SrTip = 0x02u;
        private const uint SrIf = 0x01u;

        private readonly HashSet<byte> addressedDevices = new HashSet<byte>();

        private uint prerLo;
        private uint prerHi;
        private uint ctr;
        private uint txr;
        private uint rxr;
        private uint sr;

        private bool awaitingAddress;
        private bool busBusy;
        private bool currentDirIsRead;
        private bool transactionActive;
        private II2CPeripheral currentDevice;
        private uint pendingTipReads;

        public bool ForceBusStuck { get; set; }
        public uint TransferDelayReads { get; set; }

        public uint StartCount { get; private set; }
        public uint RepeatedStartCount { get; private set; }
        public uint StopCount { get; private set; }
        public uint BytesTransmitted { get; private set; }
        public uint BytesReceived { get; private set; }
        public uint AckCount { get; private set; }
        public uint NackCount { get; private set; }
        public uint CompletedTransactions { get; private set; }
        public uint InjectedFaultCount { get; private set; }
        public uint InvalidAccessCount { get; private set; }
        public byte LastAddress { get; private set; }

        public bool IsEnabled => (ctr & CtrEn) != 0;
        public uint Prescaler => (prerHi << 8) | prerLo;
        public string BusState => ForceBusStuck ? "STUCK" : (busBusy ? "BUSY" : "IDLE");

        public long Size => 0x100;

        public Thejas32I2c(IMachine machine) : base(machine)
        {
            Reset();
        }

        public void SetDevicePresent(int address, bool present)
        {
            if (ChildCollection.TryGetValue(address, out var dev) && dev is IThejas32I2cDevice td)
            {
                td.Present = present;
            }
        }

        public override void Reset()
        {
            prerLo = 0;
            prerHi = 0;
            ctr = 0;
            txr = 0;
            rxr = 0;
            sr = 0;
            awaitingAddress = false;
            busBusy = false;
            currentDirIsRead = false;
            transactionActive = false;
            currentDevice = null;
            pendingTipReads = 0;

            ForceBusStuck = false;
            TransferDelayReads = 0;

            StartCount = 0;
            RepeatedStartCount = 0;
            StopCount = 0;
            BytesTransmitted = 0;
            BytesReceived = 0;
            AckCount = 0;
            NackCount = 0;
            CompletedTransactions = 0;
            InjectedFaultCount = 0;
            InvalidAccessCount = 0;
            LastAddress = 0;
            addressedDevices.Clear();
        }

        public string GetAddressedDevicesSummary()
        {
            if (addressedDevices.Count == 0)
            {
                return "none";
            }
            var sorted = new List<byte>(addressedDevices);
            sorted.Sort();
            var parts = new List<string>(sorted.Count);
            foreach (byte a in sorted)
            {
                parts.Add($"0x{a:X2}");
            }
            return string.Join(",", parts);
        }

        public string DumpState()
        {
            return $"I2C en={IsEnabled} prer=0x{Prescaler:X4} state={BusState} sr=0x{sr:X2} starts={StartCount} rep_starts={RepeatedStartCount} stops={StopCount} tx_bytes={BytesTransmitted} rx_bytes={BytesReceived} acks={AckCount} nacks={NackCount} txns={CompletedTransactions} faults={InjectedFaultCount} invalid={InvalidAccessCount} last_addr=0x{LastAddress:X2} addrs=[{GetAddressedDevicesSummary()}]";
        }

        private uint ComputeStatus()
        {
            bool stuck = ForceBusStuck || (currentDevice is IThejas32I2cDevice td && td.ForceStuckBus);
            if (stuck)
            {
                sr |= SrTip | SrBusy;
                return sr;
            }

            if (pendingTipReads > 0)
            {
                pendingTipReads--;
                if (pendingTipReads == 0)
                {
                    sr &= ~SrTip;
                    sr |= SrIf;
                }
            }
            return sr;
        }

        private void StartTipDelay(II2CPeripheral dev)
        {
            uint delay = TransferDelayReads;
            if (dev is IThejas32I2cDevice td && td.TransferDelayReads > delay)
            {
                delay = td.TransferDelayReads;
            }
            if (ForceBusStuck || (dev is IThejas32I2cDevice td2 && td2.ForceStuckBus))
            {
                InjectedFaultCount++;
                sr |= SrTip;
                return;
            }
            if (delay > 0)
            {
                pendingTipReads = delay;
                sr |= SrTip;
            }
            else
            {
                pendingTipReads = 0;
                sr &= ~SrTip;
                sr |= SrIf;
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            if (offset < 0 || offset > RegCrSr || (offset & 0x3) != 0)
            {
                InvalidAccessCount++;
                this.Log(LogLevel.Warning, "I2C invalid read at offset 0x{0:X}", offset);
                return 0u;
            }

            switch (offset)
            {
                case RegPrerLo:
                    return prerLo;
                case RegPrerHi:
                    return prerHi;
                case RegCtr:
                    return ctr;
                case RegTxrRxr:
                    return rxr;
                case RegCrSr:
                    return ComputeStatus();
                default:
                    InvalidAccessCount++;
                    return 0u;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if (offset < 0 || offset > RegCrSr || (offset & 0x3) != 0)
            {
                InvalidAccessCount++;
                this.Log(LogLevel.Warning, "I2C invalid write at offset 0x{0:X} val=0x{1:X}", offset, value);
                return;
            }

            switch (offset)
            {
                case RegPrerLo:
                    prerLo = value & 0xFFu;
                    break;
                case RegPrerHi:
                    prerHi = value & 0xFFu;
                    break;
                case RegCtr:
                    ctr = value & (CtrEn | CtrIen);
                    break;
                case RegTxrRxr:
                    txr = value & 0xFFu;
                    break;
                case RegCrSr:
                    HandleCommand(value & 0xFFu);
                    break;
                default:
                    InvalidAccessCount++;
                    break;
            }
        }

        private void HandleCommand(uint cr)
        {
            if ((cr & CrIack) != 0)
            {
                sr &= ~SrIf;
            }

            if (!IsEnabled)
            {
                return;
            }

            if ((cr & CrSta) != 0)
            {
                StartCount++;
                if (busBusy)
                {
                    RepeatedStartCount++;
                }
                busBusy = true;
                awaitingAddress = true;
                sr |= SrBusy;
            }

            if ((cr & CrWr) != 0)
            {
                if (awaitingAddress)
                {
                    awaitingAddress = false;
                    byte addr7 = (byte)((txr >> 1) & 0x7Fu);
                    bool isRead = (txr & 0x01u) != 0;
                    LastAddress = addr7;
                    addressedDevices.Add(addr7);

                    if (ChildCollection.TryGetValue(addr7, out var dev))
                    {
                        bool present = true;
                        bool forceNack = false;
                        if (dev is IThejas32I2cDevice td)
                        {
                            present = td.Present;
                            forceNack = td.ForceAddressNack;
                        }

                        if (present && !forceNack)
                        {
                            currentDevice = dev;
                            currentDirIsRead = isRead;
                            transactionActive = true;
                            sr &= ~SrRxAck;
                            AckCount++;
                            if (dev is IThejas32I2cDevice tdStart)
                            {
                                tdStart.OnTransactionStart(isRead);
                            }
                            this.Log(LogLevel.Debug, "I2C ADDR 0x{0:X2} ({1}) -> ACK", addr7, isRead ? "R" : "W");
                        }
                        else
                        {
                            currentDevice = null;
                            transactionActive = false;
                            sr |= SrRxAck;
                            NackCount++;
                            InjectedFaultCount++;
                            this.Log(LogLevel.Info, "I2C ADDR 0x{0:X2} ({1}) -> NACK (present={2}, force_nack={3})", addr7, isRead ? "R" : "W", present, forceNack);
                        }
                    }
                    else
                    {
                        currentDevice = null;
                        transactionActive = false;
                        sr |= SrRxAck;
                        NackCount++;
                        this.Log(LogLevel.Info, "I2C ADDR 0x{0:X2} ({1}) -> NACK (no device)", addr7, isRead ? "R" : "W");
                    }
                    StartTipDelay(currentDevice);
                }
                else
                {
                    BytesTransmitted++;
                    if (currentDevice != null && !currentDirIsRead)
                    {
                        bool ack = true;
                        if (currentDevice is IThejas32I2cDevice td)
                        {
                            ack = td.WriteByte((byte)txr);
                        }
                        else
                        {
                            currentDevice.Write(new[] { (byte)txr });
                        }
                        if (ack)
                        {
                            sr &= ~SrRxAck;
                            AckCount++;
                        }
                        else
                        {
                            sr |= SrRxAck;
                            NackCount++;
                            InjectedFaultCount++;
                        }
                    }
                    else
                    {
                        sr |= SrRxAck;
                        NackCount++;
                    }
                    StartTipDelay(currentDevice);
                }
            }
            else if ((cr & CrRd) != 0)
            {
                bool masterAck = (cr & CrNack) == 0;
                if (currentDevice != null && currentDirIsRead)
                {
                    byte val;
                    if (currentDevice is IThejas32I2cDevice td)
                    {
                        val = td.ReadByte(masterAck);
                    }
                    else
                    {
                        var buf = currentDevice.Read(1);
                        val = (buf != null && buf.Length > 0) ? buf[0] : (byte)0xFF;
                    }
                    rxr = val;
                    BytesReceived++;
                    if (masterAck)
                    {
                        AckCount++;
                    }
                    else
                    {
                        NackCount++;
                    }
                }
                else
                {
                    rxr = 0xFFu;
                    NackCount++;
                }
                StartTipDelay(currentDevice);
            }

            if ((cr & CrSto) != 0)
            {
                StopCount++;
                if (transactionActive)
                {
                    CompletedTransactions++;
                    transactionActive = false;
                }
                if (currentDevice is IThejas32I2cDevice tdStop)
                {
                    tdStop.OnTransactionStop();
                }
                else
                {
                    currentDevice?.FinishTransmission();
                }
                currentDevice = null;
                awaitingAddress = false;
                busBusy = false;
                sr &= ~SrBusy;
            }
        }
    }
}


