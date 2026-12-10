// Прямой старт mainline-ядра degas через его собственный EFI stub.
//
// Чем отличается от AndroidEfiBoot.h и почему нельзя переиспользовать его:
//
//  1. Размер и CRC. AndroidEfiBoot.h жёстко проверяет стоковое ядро
//     (ANDROID_IMAGE_SIZE / ANDROID_IMAGE_CRC из AndroidImageConfig.h). У
//     mainline Image другие значения, поэтому здесь они берутся из
//     MainlineImageConfig.h — он генерируется из голого Image тем же
//     tools/extract_kernel.py, но с ключом --image.
//
//  2. AndroidMemoryViewStart() не вызывается. Этот вызов ставит всем GOP
//     PixelFormat = PixelBltOnly, а EFI stub такие режимы пропускает
//     (libstub/gop.c:451): setup_primary_display() вернул бы NULL и консоли на
//     экране не было. Для mainline важно ровно обратное — оставить GOP как есть,
//     чтобы stub сам измерил его и положил screen_info в
//     sysfb_primary_display (libstub/primary_display.c).
//
//  3. /chosen правится здесь, а не берётся как есть. LK кладёт на
//     0x47c80000 **стоковое вендорское** дерево (MemoryMapLib.c:36), и его
//     bootargs написаны для вендорного 6.1: там `root=/dev/ram`,
//     `initcall_blacklist=ufshcd_core_init` (UFS выключен!), `8250.nr_uarts=4`
//     и `linux,initrd-start/end`, указывающие на 0x66f00000, где в нашем
//     boot.img ничего нет. Ядро получало чужую командную строку и искало
//     initrd в пустоте — проверено на железе 2026-11-21 17:20.
//
// Наличие ядра определяется по MainlineImageConfig.h, как у Android: если
// заголовка нет, образ собран без mainline и пункт меню только сообщает об этом.
#if defined(__has_include)
#if __has_include("MainlineImageConfig.h")
#include "MainlineImageConfig.h"
#define DEGAS_MAINLINE_PACKAGED 1
#endif
#endif
#ifndef DEGAS_MAINLINE_PACKAGED
#define DEGAS_MAINLINE_PACKAGED 0
#endif

#if DEGAS_MAINLINE_PACKAGED
#include <Guid/Fdt.h>
#include <Library/FdtLib.h>

// 0x44600000, а не 0x42200000: по этому адресу лежит стоковое Android-ядро,
// которое нужно пункту ANDROID. Когда оба пути делили один адрес, boot.img с
// mainline ломал возврат в Android (2026-11-21: ANDROID дал EFI_CRC_ERROR).
// Регион описан в MemoryMapLib.c ("mainline Image"), без него область не
// попадает в MMU. Те же значения — в tools/pack_bootimg.py (MAINLINE_BASE).
#define MAINLINE_IMAGE_BASE 0x44600000ULL
#define MAINLINE_FDT_BASE   0x47c80000ULL
#define MAINLINE_FDT_LIMIT  0x80000U

// Ровно то, что ставит tools/make_mainline_dtb.py: консоль на экране, полный
// лог, ramoops в нашей зоне (MemoryMapLib "Ramoops" 0x480af000), паника с
// перезагрузкой через 10 с, чтобы устройство вернулось в меню само.
// Корня здесь нет намеренно: rootfs появится на UFS позже (§5), а пока задача
// прогона — увидеть лог ядра на экране и в ramoops.
//
// Раскладка ramoops — считаем явно, потому что здесь легко ошибиться.
// `ramoops_init()` (fs/pstore/ram.c:786) делит mem_size так:
//   dump_mem_sz = size - console_size - ftrace_size - pmsg_size
// и дальше `ramoops_init_przs()` режет dump_mem_sz на записи по record_size.
// По умолчанию record_size = MIN_MEM_SIZE = 4096, а `bufsize` для дампа
// берётся как dprzs[0]->buffer_size == record_size + заголовок PRZ
// (ram.c:840). Поэтому прежние console_size=0x40000 + pmsg_size=0x80000
// при mem_size=0xe0000 давали dmesg-зону всего 4112 байт, и дамп упирался в
// ~6.7 КБ независимо от kmsg_bytes — именно поэтому четыре прогона подряд
// лог был одинакового размера и причина -517 оставалась невидимой.
//
// Теперь: console_size и pmsg_size не задаём вовсе (CONFIG_PSTORE_CONSOLE и
// CONFIG_PSTORE_PMSG выключены — эти зоны простаивали), ftrace_size=0.
// Прежние console=0x40000 и pmsg=0x80000 занимали 0xc0000 из 0xe0000, и
// dmesg доставалось 0x1f000 = 126976 байт — но порезанных на 31 запись по
// 4096. Отсюда и постоянные 6.7 КБ.
//
// Сейчас: mem_size = record_size = 0x1f000, без console/pmsg/ftrace.
//   dump_mem_sz = 0x1f000
//   cnt = 0x1f000 / 0x1f000 = 1
//   bufsize = dprzs[0]->buffer_size = 0x1f000 + PRZ_HDR = 126992
//   kmsg_bytes = 0x1f000 — иначе pstore_dump читает min(kmsg_bytes, bufsize)
//
// РАСКЛАДКА (зоны не пересекаются, console на своём месте):
//   0x48090000 + 0x1f000 = 0x480af000   <- конец dmesg
//   0x480af000 + 0x40000 = 0x480ef000   <- console, ровно MemoryMapLib "Ramoops"
//   mem_size = 0x1f000 + 0x40000 = 0x5f000
//
// ДВЕ ОШИБКИ, найденные 2026-11-24 по логам 23:46 и 00:05.
//
// 1. console_size=0x40000 ОБНУЛЯЛ ЛОГ ПРОШИВКИ. console-зона ядра при таком
//    размере занимает 0x480af000..0x480ef000 — ровно ту память, куда пишет
//    SerialPortWrite (ZONE_BASE 0x480af000). При старте ядро вызывает
//    persistent_ram_post_init() для console-зоны с PRZ_FLAG_ZAP_OLD
//    (fs/pstore/ram.c:794 передаёт флаг 0 -> ZAP_OLD ставится по умолчанию),
//    находит валидную сигнатуру (её поставила прошивка), делает
//    persistent_ram_save_old() и затем persistent_ram_zap(): start=0, size=0
//    (ram_core.c:401-406). Итог: лог прошивки стирается при каждой загрузке
//    LINUX, и читать через Android нечего. Поэтому console_size=0.
//
// 2. ДАМП БЫЛ СЖАТЫЙ, и мой читатель его отбрасывал. CONFIG_PSTORE_COMPRESS=y,
//    compress по умолчанию "deflate" (platform.c:90), big_oops_buf != NULL ->
//    record.compressed=true, в зоне лежит zlib-поток, а не текст "Panic#1".
//    Проверка `Buf[0]=='P'` такой дамп не пропускала, и KLOG не печатался
//    даже когда дамп был. Отсюда `pstore.compress=none`: дамп пишется
//    открытым текстом, и его видно и прошивке, и человеку.
//
// ПРЕЖНИЙ КОММЕНТАРИЙ (оставлен для истории): по адресу 0x480af000 пишет СВОЙ лог
// прошивки (degas-diagnostic-log.patch, ZONE_BASE 0x480af000), и ядро видит
// его именно как `console-ramoops-0`. Убрать console-зону — потерять лог
// прошивки (§7), поэтому console_size=0x40000, а не 0.
//
// ПОЧЕМУ pmsg_size И ftrace_size — ЯВНЫЕ НУЛИ. Их дефолты не ноль, а
// MIN_MEM_SIZE (4096) каждый (ram.c:36,41,45), и вычитаются из mem_size до
// расчёта dmesg. Прогон 22:32 это доказал: при mem_size=0x1f000 и без явных
// нулей dump_mem_sz = 0x1f000 - 3*4096 = 0x1c000 < record_size, cnt=0,
// ramoops_init_przs() упал с "record count == 0", ramoops не зарегистрировался
// и `dmesg-ramoops-0` ИСЧЕЗ из pstore — лога не стало вовсе.
//
// ПОЧЕМУ ИМЕННО 0x1f000 И НЕ БОЛЬШЕ. Зона `Ramoops` в MemoryMapLib.c —
// 0x480af000..0x480ef000, и по этому же адресу пишет лог ПРОШИВКИ
// (degas-diagnostic-log.patch, ZONE_BASE 0x480af000), а нужен он для отладки
// самой прошивки (§7). Дамп ядра начинается с 0x48090000, поэтому его
// потолок — ровно 0x480af000:
//   0x48090000 + 0x1f000 = 0x480af000
// И важно: mem_size оставлен РАВНЫМ record_size намеренно. Если задать
// mem_size=0xe0000 при record_size=0x1f000, получится cnt=7, зона растянется
// до 0x48170000 и затрёт лог прошивки при каждой панике. Проверено расчётом,
// а не на глаз: 0xe0000 / 0x1f000 = 7.
// `max_dump_cnt` из cmdline не настраивается, поэтому cnt ограничивается
// только размером: mem_size < 2*record_size.
//
// `earlycon=efifb`, а не `earlycon=efi`: драйвер регистрируется именно под
// этим именем (`EARLYCON_DECLARE(efifb, ...)` в drivers/firmware/efi/earlycon.c:275).
// С несуществующим именем параметр молча не находит драйвер, и ранняя
// консоль отсутствует — поэтому паника 2026-11-23 была не видна на экране.
// Работает только при VIDEO_TYPE_EFI и lfb_depth == 32; DegasGopDxe отдаёт
// PixelBlueGreenRedReserved8BitPerColor, отсюда 32.
// После регистрации tty0 ранняя EFI-консоль должна отключиться.
// Иначе она пишет в память экрана одновременно с DRM.
STATIC CONST CHAR8 mMainlineBootargs[]=
 "console=tty0 loglevel=8 ignore_loglevel earlycon=efifb"
 " panic=10 oops=panic"
 " ramoops.mem_address=0x48090000 ramoops.mem_size=0x1f000"
 " ramoops.record_size=0x1f000"
 " ramoops.console_size=0 ramoops.pmsg_size=0 ramoops.ftrace_size=0"
 " pstore.backend=ramoops pstore.kmsg_bytes=0x1f000"
 " pstore.compress=none"
 // initcall_debug УБРАН 2026-11-24: он печатает по две строки на каждый из
 // ~1700 initcall, и кольцо printk (CONFIG_LOG_BUF_SHIFT=17, 128 КиБ)
 // вытесняет ранние сообщения. Замер 13:45 это доказал: дамп был полным
 // (126945 из 126976 байт), но содержал только 37..59 с, а сообщения
 // ufs_mtk_probe с 1-й секунды в него не попали. Без initcall_debug тех же
 // 128 КиБ хватит на весь лог до паники, и ранние строки UFS сохранятся.
 " 8250.nr_uarts=0"
 // fw_devlink=permissive добавлен 2026-11-24 14:35. Без него probe UFS
 // НЕ ВЫЗЫВАЕТСЯ ВООБЩЕ: у узла ufshci в дереве есть `clocks` на
 // /syscon@10000000 (mt6897-topckgen), /syscon@112b8000 (ufscfg_ao) и
 // /syscon@112bb000 (ufscfg_pdn). Драйверов для этих compatible в mainline
 // нет, поставщики никогда не станут AVAILABLE, и
 // device_links_check_suppliers() (drivers/base/dd.c:669) возвращает
 // -EPROBE_DEFER ДО вызова ufs_mtk_probe. Отсюда и 7 мкс, и полное
 // отсутствие сообщений драйвера (find ti,syscon-reset fail, phys node
 // found, Unable to find clocks) в дампе 0..11 с — их печатать было некому.
 //
 // permissive переводит связи в DL_FLAG_SYNC_STATE_ONLY, а такие
 // device_links_check_suppliers пропускает. Probe дойдёт до драйвера, и мы
 // наконец увидим ЕГО сообщения. Это не «лечение» отсутствующего clk-слоя
 // mt6897, а снятие блокировки, чтобы увидеть настоящую ошибку.
 " fw_devlink=permissive"
 // ПУТЬ A, прогон 2026-11-24 16:10: корень на свободном разделе opcust.
 //
 // PARTUUID взят ДОСЛОВНО из строки, которую ядро печатает в
 // "available partitions" (прогон 15:12):
 //     103:00045  409600 sdc85 34313666-6332-6334-3766-326634326165
 // Это не выдуманное значение: block/early-lookup.c:26 (match_dev_by_uuid)
 // сравнивает strncasecmp именно с bd_meta_info->uuid, а его печатает
 // printk_all_partitions (block/early-lookup.c:300). Раскодированное
 // "416fc2c47f2f42ae" писать НЕЛЬЗЯ — с ним сравнение не совпадёт.
 //
 // Раздел opcust (sdc85) выбран потому, что замер md5 всего раздела совпал
 // с md5 нулей побайтово: он пуст, данные пользователя не затрагиваются,
 // GPT не правится. Это путь A: проверить цепочку корня до multi-user,
 // не рискуя userdata.
 //
 // init=/usr/lib/systemd/systemd указан явно: ядро без initramfs
 // пробует /sbin/init, /etc/init, /bin/init, /bin/sh (init/main.c:1621);
 // /sbin -> usr/sbin -> ../lib/systemd/systemd резолвится, но явный путь
 // убирает зависимость от symlink-цепочки и сразу виден в логе.
 " root=PARTUUID=34313666-6332-6334-3766-326634326165"
 " rootfstype=ext4 rw rootwait init=/usr/lib/systemd/systemd";

// Переписать /chosen так, как его ждёт mainline. Работает на копии: исходное
// дерево лежит в reserved-памяти и трогать его нельзя.
// FdtLib возвращает 0 при успехе (INT32), а не EFI_STATUS.
// Убрать зависимости UFS, которых в mainline нет, но которые есть в вендорском
// дереве. Без этого ufshcd-mtk навсегда остаётся в -EPROBE_DEFER и диск не
// появляется — проверено на железе 2026-11-23 (dmesg-ramoops-0:
// `probe of 112b0000.ufshci with driver ufshcd-mtk returned -517`).
//
// Три правки, каждая обоснована кодом mainline, а не догадкой:
//
//  1. `/soc/syscon@112b8000/reset-controller` — узел `ti,syscon-reset`.
//     ufs_mtk_probe() (drivers/ufs/host/ufs-mediatek.c:2388) ищет его через
//     of_find_compatible_node и, найдя, ставит device_link. Если поставщик не
//     пробнулся, link->status == DL_STATE_DORMANT и probe возвращает -517.
//     Поставщик не пробнится, потому что reset-ti-syscon.c:167 делает
//     syscon_node_to_regmap(np->parent), а родитель syscon@112b8000 имеет
//     compatible = "mediatek,mt6897-ufscfg_ao", "syscon", "simple-mfd" —
//     "syscon" вторым, а of_match идёт по первому, поэтому syscon не
//     регистрируется и возвращается -EPROBE_DEFER.
//     Удаление узла безопасно: в ufs_mtk_probe это ветка skip_reset, а
//     ufs_mtk_init_reset() (стр. 237) при отсутствии контроллера просто
//     оставляет NULL (стр. 226-233) и не считает это ошибкой.
//
//  2. `clock-names` у UFS. ufshcd_parse_clock_info()
//     (drivers/ufs/host/ufshcd-pltfrm.c:30) при отсутствии свойства печатает
//     "Unable to find clocks, assuming enabled" и выходит БЕЗ ошибки.
//     Провайдеров mt6897-topckgen/ufscfg_ao/ufscfg_pdn в mainline нет, поэтому
//     оставленное свойство дало бы -517 на devm_clk_get.
//
//  3. `freq-table-hz` — парное к (2): без clock-names оно не читается, а
//     оставленное в одиночку даёт "len mismatch" (-EINVAL).
//
// `resets`/`reset-names` у самого UFS не трогаем: их читает
// devm_reset_control_get по имени, и ошибка там не фатальна (стр. 229-233).
STATIC INT32 MainlineDropUfsVendorDeps(VOID *Fdt){
 INT32 N,Status,Ufs;
 UINTN Round;
 // Ищем так же, как это делает само ядро: of_find_compatible_node() в
 // ufs_mtk_probe (drivers/ufs/host/ufs-mediatek.c:2388) ищет по compatible
 // `ti,syscon-reset`, а не по пути. Поэтому и здесь поиск идёт по compatible.
 //
 // Пути в прошлых попытках были записаны по отступам .dts и оказались
 // неверными (узлы лежат в корне, а не в /soc), а `continue` глотал ошибку
 // молча — два прогона дали тот же -517. Поиск по compatible от пути не
 // зависит вовсе.
 //
 // Удаление в несколько проходов: fdt_del_node сдвигает офсеты, поэтому
 // после каждого удаления поиск начинается заново с -1 (с начала дерева).
 for(Round=0;Round<8;Round++){
  N=FdtNodeOffsetByCompatible(Fdt,-1,"ti,syscon-reset");
  if(N<0)break;
  {CHAR8 Path[128];
   Path[0]=0;
   FdtGetPath(Fdt,N,Path,sizeof(Path));
   DEBUG((DEBUG_ERROR,"DEGAS MAINLINE ti,syscon-reset at %d path=%a\n",N,Path));}
  Status=FdtDelNode(Fdt,N);
  DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del ti,syscon-reset = %d\n",Status));
  if(Status)return Status;
 }
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE ti,syscon-reset nodes left=%u\n",(UINT32)Round));

 // UFS: убрать требования к клокам. clock-names и freq-table-hz — пара;
 // ufshcd_parse_clock_info (drivers/ufs/host/ufshcd-pltfrm.c:30) без
 // clock-names печатает "assuming enabled" и выходит без ошибки, поэтому
 // провайдеры mt6897-topckgen/ufscfg_ao/ufscfg_pdn (их в mainline нет) больше
 // не нужны.
 Ufs=FdtNodeOffsetByCompatible(Fdt,-1,"mediatek,mt8183-ufshci");
 if(Ufs<0)Ufs=FdtNodeOffsetByCompatible(Fdt,-1,"mediatek,mt8195-ufshci");
 if(Ufs<0){DEBUG((DEBUG_ERROR,"DEGAS MAINLINE NO UFS NODE\n"));return 0;}
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE UFS node at %d\n",Ufs));
 // -1 = -FDT_ERR_NOTFOUND: свойства уже нет, дерево и так правильное.
 Status=FdtDelProp(Fdt,Ufs,"clock-names");
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del clock-names = %d\n",Status));
 if(Status && Status!=-1)return Status;
 Status=FdtDelProp(Fdt,Ufs,"freq-table-hz");
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del freq-table-hz = %d\n",Status));
 if(Status && Status!=-1)return Status;

 // Питание. `vcc-supply` указывает на mt6363_vemc, `vccq-supply` — на
 // 8_vbuck3 (PMIC mt6315), `dvfsrc-vcore-supply` — на iommu-debug. Драйверов
 // этих PMIC в mainline нет, поэтому devm_regulator_get() получает узел с
 // phandle, но без привязанного драйвера, и regulator core возвращает
 // -EPROBE_DEFER (drivers/regulator/core.c:2490 — это проверка
 // coupling_desc.n_resolved). А ufshcd_init_vreg() (ufshcd.c:9801)
 // вызывает devm_regulator_get для vcc/vccq, и его ошибка фатальна:
 // ufshcd_init:10011 -> goto out_disable_clks.
 //
 // ВАЖНО: убрать `*-supply` — не то же самое, что оставить их в покое.
 // ufshcd_parse_regulator_info (ufshcd-pltfrm.c) при ОТСУТСТВИИ свойства
 // печатает "Unable to find ... assuming enabled" и оставляет vreg == NULL,
 // а ufshcd_get_vreg() при NULL сразу выходит с успехом. То есть без этих
 // свойств UFS работает как на плате, где питание всегда включено — что для
 // нас верно, потому что питание UFS выставил ещё LK до старта ядра.
 // `dvfsrc-vcore` читается через devm_regulator_get_optional, он не фатален.
 Status=FdtDelProp(Fdt,Ufs,"vcc-supply");
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del vcc-supply = %d\n",Status));
 if(Status && Status!=-1)return Status;
 Status=FdtDelProp(Fdt,Ufs,"vccq-supply");
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del vccq-supply = %d\n",Status));
 if(Status && Status!=-1)return Status;

 // ГЛАВНАЯ ПРИЧИНА -517, найдена по логу ядра 2026-11-24 13:43.
 //
 // Удалив узлы `ti,syscon-reset` (phandle 0x10e), я оставил у UFS ссылки на
 // них: `resets = <0x10e 0 0x10e 1 0x10e 2>` и `reset-names`. Ядро при
 // разборе дерева печатает
 //     OF: /soc/ufshci@112b0000: could not find phandle 270
 // (270 = 0x10e) и не может разрешить ссылку. Именно из-за этого
 // `ufs_mtk_probe` возвращал -EPROBE_DEFER за 7 мкс: ссылка на сброс
 // не разрешается, и probe откладывается навсегда.
 //
 // Удалять надо не только узлы-поставщики, но и свойства-потребители:
 // ссылка на несуществующий phandle — это ошибка разбора, а не «мягкий»
 // пропуск. `resets` читает devm_reset_control_get по имени из
 // `reset-names`, но до этого ядро разбирает само свойство `resets`.
 Status=FdtDelProp(Fdt,Ufs,"resets");
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del resets = %d\n",Status));
 if(Status && Status!=-1)return Status;
 Status=FdtDelProp(Fdt,Ufs,"reset-names");
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE del reset-names = %d\n",Status));
 if(Status && Status!=-1)return Status;
 return 0;
}

STATIC INT32 MainlinePatchChosen(VOID *Fdt){
 INT32 Chosen,Status;
 Status=MainlineDropUfsVendorDeps(Fdt);
 if(Status)return Status;
 Chosen=FdtPathOffset(Fdt,"/chosen");if(Chosen<0)return -1;
 // Стоковая строка 946 символов, наша 362 — дерево только ужимается, места
 // хватает без роста.
 Status=FdtSetProp(Fdt,Chosen,"bootargs",mMainlineBootargs,
  (UINT32)AsciiStrLen(mMainlineBootargs)+1);
 if(Status)return Status;
 // initrd по этим адресам в boot.img нет: pack_bootimg.py его не кладёт.
 // Оставленные свойства заставят ядро читать 56.9 МиБ нулей как ramdisk.
 Status=FdtDelProp(Fdt,Chosen,"linux,initrd-start");if(Status)return Status;
 Status=FdtDelProp(Fdt,Chosen,"linux,initrd-end");if(Status)return Status;
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE chosen patched bootargs=%u bytes\n",
  (UINT32)AsciiStrLen(mMainlineBootargs)));
 return 0;
}

// Прочитать дамп ядра из зоны ramoops В ЛОГ ПРОШИВКИ.
//
// Зачем это нужно. Ядро mainline паникует и пишет дамп в зону по адресу
// `ramoops.mem_address`, но Android эту зону при своей загрузке переразмечает
// по СВОИМ параметрам (`/proc/cmdline`: mem_size=0xe0000, console_size=0x40000,
// pmsg_size=0x80000, record_size по умолчанию 4096), и наш дамп перестаёт
// читаться как `dmesg-ramoops-0`. Проверено на железе: после такого прогона в
// `/sys/fs/pstore/` остаётся только `console-ramoops-0`.
//
// Поэтому лог забирает сама прошивка — при СЛЕДУЮЩЕМ старте, до меню. Её
// собственный лог (SerialPortWrite, зона 0x480af000) читается через Android
// всегда, независимо от раскладки ramoops.
//
// Раскладка PRZ (fs/pstore/ram_core.c:32): { uint32 sig; atomic start;
// atomic size; uint8 data[]; } — 12 байт заголовка, данные с +12, кольцо.
// Сигнатура PERSISTENT_RAM_SIG = 0x43474244 ("DBGC").
//
// Регион для поиска взят из MemoryMapLib ("Ramoops" 0x480af000 + 0x40000) и
// cmdline ядра (mem_address 0x48090000). Читаем весь диапазон 0x48090000..
// 0x480f0000 по 4096 (шаг записи по умолчанию), и для каждой записи с валидной
// сигнатурой печатаем начало данных. Так дамп находится независимо от того,
// какую именно запись выбрал `dump_write_cnt`.
STATIC VOID MainlineDumpKernelLog(VOID){
 UINT64 Addr;UINT32 I,Size;
 STATIC UINT8 Buf[0x400];
 // Зона ядра: 0x48090000..0x480af000 (ramoops.mem_address=0x48090000,
 // mem_size=0x1f000). console_size=0, поэтому зону лога прошивки
 // (0x480af000) ядро не обнуляет.
 //
 // ЗАМЕР 2026-11-24 13:35 (прогон 01:00) дал точный ответ на прежнее
 // противоречие: после паники в заголовке стоит
 //     sig=43474244 size=126936 start=126936
 // то есть ядро пишет дамп ЦЕЛИКОМ (126936 из 126976), `record_size=0x1f000`
 // работает, и зону никто не портил. Прежние 4084 байта были не от Android
 // и не от сжатия, а от МОЕЙ ЖЕ строки `if(Size>0xff4)Size=0xff4` — она
 // осталась от старой раскладки, когда зона была 4096. Ограничение снято.
 //
 // Писать буфером на 127 КБ нельзя (в PEI/DXE это лишняя страница и риск
 // переполнения стека), поэтому печатаем кусками через маленький Buf.
 for(Addr=0x48090000ULL;Addr<0x480af000ULL;Addr+=0x1000){
  if(*(volatile UINT32 *)(UINTN)Addr!=0x43474244u)continue;
  Size=*(volatile UINT32 *)(UINTN)(Addr+8);
  if(Size<32)continue;
  {CHAR8 Hdr[96];UINTN L;
   L=AsciiSPrint(Hdr,sizeof(Hdr),"KLOG addr=%lx size=%u\n",(UINT64)Addr,Size);
   SerialPortWrite((UINT8 *)Hdr,L);}
  // persistent_ram_zap() обнуляет кольцо перед записью дампа (ram.c:378),
  // и замер подтвердил start==size==126936, то есть данные линейны с +12.
  for(I=0;I<Size;I+=sizeof(Buf)){
   UINT32 Chunk=Size-I;
   UINT32 K;
   if(Chunk>sizeof(Buf))Chunk=sizeof(Buf);
   for(K=0;K<Chunk;K++){
    UINT8 C=*(volatile UINT8 *)(UINTN)(Addr+12+I+K);
    Buf[K]=(C==0 || (C<32 && C!='\n' && C!='\t'))?'.':C;
   }
   SerialPortWrite(Buf,Chunk);
  }
  SerialPortWrite((UINT8 *)"\nKLOG END\n",9);
 }
}

// Отключить reset-only watchdog перед передачей управления ядру.
// Своя копия, а не AndroidWatchdogStop() из AndroidEfiBoot.h: тот файл уже
// правит degas-android-kernel.patch, и перенос функции туда давал конфликт
// хунков. Тело идентично (MmioWrite32 на 0x1c00a000), адрес — тот же, что в
// MemoryMapLib ("Watchdog" 0x1c00a000).
STATIC VOID MainlineWatchdogStop(VOID){
 UINT32 Mode=MmioRead32(0x1c00a000);
 MmioWrite32(0x1c00a000,0x22000000u|((Mode&0x00ffffffu)&~1u));MemoryFence();
}

STATIC EFI_STATUS MainlineBoot(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop){
 VOID *Image=(VOID *)(UINTN)MAINLINE_IMAGE_BASE,*Fdt=(VOID *)(UINTN)MAINLINE_FDT_BASE;
 VOID *Copy=NULL,*OldFdt=NULL;CONST CHAR8 *Args;CHAR16 *Options=NULL;
 EFI_HANDLE Kernel=NULL;EFI_LOADED_IMAGE_PROTOCOL *Loaded;
 EFI_STATUS S;INT32 Chosen,Length;UINT32 Crc,Total,Stage=0;
 UINTN I,N;BOOLEAN TableInstalled=FALSE,KeepOptions=FALSE,KeepFdt=FALSE;EFI_STATUS Cleanup;
 STATIC CONST CHAR8 Extra[]=" acpi=off efi=noruntime";
 struct {MEMMAP_DEVICE_PATH Memory;EFI_DEVICE_PATH_PROTOCOL End;} Path={
  {{HARDWARE_DEVICE_PATH,HW_MEMMAP_DP,{sizeof(MEMMAP_DEVICE_PATH),0}},EfiBootServicesData,
   MAINLINE_IMAGE_BASE,MAINLINE_IMAGE_BASE+MAINLINE_IMAGE_SIZE-1},
  {END_DEVICE_PATH_TYPE,END_ENTIRE_DEVICE_PATH_SUBTYPE,{sizeof(EFI_DEVICE_PATH_PROTOCOL),0}}
 };
 // Диагностика GOP до старта ядра. Разделяет две гипотезы о молчании:
 //   FMT 0 = PixelBltOnly (stub пропустит такой GOP, gop.c:451 -> консоли нет),
 //        1 = RGB, 2 = BGR, 3 = BitMask (все три годятся).
 //   W/H — разрешение, BPP — бит на пиксель по lfb_depth (earlycon требует 32).
 {CHAR8 T[64];EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Mi=Gop->Mode?Gop->Mode->Info:NULL;
  UINT32 Fmt=Mi?(UINT32)Mi->PixelFormat:9;
  // 32 бита на пиксель только у RGB/BGR 8:8:8 (FMT 1 и 2). У BitMask глубина
  // не фиксирована, и earlycon её не примет (efi_earlycon_setup требует 32).
  UINT32 Bpp=(Fmt==1||Fmt==2)?32:0;
  AsciiSPrint(T,sizeof(T),"GOP FMT %u W %u H %u BPP %u",Fmt,
   Mi?Mi->HorizontalResolution:0,Mi?Mi->VerticalResolution:0,Bpp);
  Label(Gop,1800,T);}
 Label(Gop,1690,"MAINLINE EFI VALIDATING");BootWatchdogFeed();
 // Без ConOut сообщения stub'а уходят в никуда: меню рисует через GOP напрямую.
 // Ошибку здесь не считаем фатальной — ядро стартует и без неё, а консоль
 // tty0 зависит от screen_info, а не от ConOut.
 WindowsConsole();
 S=EFI_COMPROMISED_DATA;
 if(ReadUnaligned16(Image)!=0x5a4d || ReadUnaligned32((UINT32 *)((UINT8 *)Image+56))!=0x644d5241)goto Done;
 S=gBS->CalculateCrc32(Image,MAINLINE_IMAGE_SIZE,&Crc);if(EFI_ERROR(S))goto Done;
 if(Crc!=MAINLINE_IMAGE_CRC){S=EFI_CRC_ERROR;goto Done;}
 Stage=1;S=EFI_COMPROMISED_DATA;
 if(FdtCheckHeader(Fdt))goto Done;
 Total=FdtTotalSize(Fdt);if(Total<40 || Total>MAINLINE_FDT_LIMIT)goto Done;
 Chosen=FdtPathOffset(Fdt,"/chosen");if(Chosen<0)goto Done;
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE source CRC=%08x fdt_bytes=%u\n",Crc,Total));
 Stage=2;Copy=AllocatePages(EFI_SIZE_TO_PAGES(Total+4096));S=EFI_OUT_OF_RESOURCES;if(!Copy)goto Done;
 if(FdtOpenInto(Fdt,Copy,(INT32)(Total+4096))){S=EFI_COMPROMISED_DATA;goto Done;}
 Stage=3;if(MainlinePatchChosen(Copy)){S=EFI_COMPROMISED_DATA;goto Done;}
 Chosen=FdtPathOffset(Copy,"/chosen");S=EFI_COMPROMISED_DATA;if(Chosen<0)goto Done;
 Args=FdtGetProp(Copy,Chosen,"bootargs",&Length);
 if(!Args || Length<1 || Length>8192 || Args[Length-1]!=0 || AsciiStrnLenS(Args,Length)!=(UINTN)Length-1)goto Done;
 // acpi=off: дерево даём сами, ACPI от прошивки mainline не нужен.
 // efi=noruntime: SetVirtualAddressMap не отлажен, без него меньше переменных.
 N=(UINTN)Length-1+sizeof(Extra)-1;Options=AllocateZeroPool((N+1)*sizeof(CHAR16));S=EFI_OUT_OF_RESOURCES;if(!Options)goto Done;
 for(I=0;I<(UINTN)Length-1;I++){if((UINT8)Args[I]>127){S=EFI_UNSUPPORTED;goto Done;}Options[I]=(CHAR16)Args[I];}
 for(UINTN J=0;J<sizeof(Extra)-1;J++)Options[I+J]=(CHAR16)Extra[J];
 N=I+sizeof(Extra)-1;Options[N]=0;
 for(I=0;I<gST->NumberOfTableEntries;I++)if(CompareGuid(&gST->ConfigurationTable[I].VendorGuid,&gFdtTableGuid))OldFdt=gST->ConfigurationTable[I].VendorTable;
 Stage=4;S=gBS->InstallConfigurationTable(&gFdtTableGuid,Copy);if(EFI_ERROR(S))goto Done;TableInstalled=TRUE;
 Stage=5;Label(Gop,1690,"MAINLINE EFI LOAD KERNEL");BootWatchdogFeed();
 S=gBS->LoadImage(FALSE,mCheckpointImage,(EFI_DEVICE_PATH_PROTOCOL *)&Path,Image,MAINLINE_IMAGE_SIZE,&Kernel);if(EFI_ERROR(S))goto Done;
 Stage=6;S=gBS->HandleProtocol(Kernel,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded);if(EFI_ERROR(S))goto Done;
 Loaded->LoadOptions=Options;Loaded->LoadOptionsSize=(UINT32)((N+1)*sizeof(CHAR16));
 Stage=7;Label(Gop,1690,"MAINLINE EFI START");
 gBS->SetWatchdogTimer(0,0,0,NULL);MainlineWatchdogStop();
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE START IMAGE base=%p bytes=%Lu cmdline=%a\n",Loaded->ImageBase,(UINT64)Loaded->ImageSize,Args));
 S=gBS->StartImage(Kernel,NULL,NULL);
 if(!EFI_ERROR(S))S=EFI_ABORTED;
Done:
 DEBUG((DEBUG_ERROR,"DEGAS MAINLINE return stage=%u status=%r\n",Stage,S));
 if(Kernel){Cleanup=gBS->UnloadImage(Kernel);if(EFI_ERROR(Cleanup)){KeepOptions=TRUE;DEBUG((DEBUG_ERROR,"DEGAS MAINLINE unload=%r retaining load options\n",Cleanup));}}
 if(TableInstalled){Cleanup=gBS->InstallConfigurationTable(&gFdtTableGuid,OldFdt);if(EFI_ERROR(Cleanup)){KeepFdt=TRUE;DEBUG((DEBUG_ERROR,"DEGAS MAINLINE table restore=%r retaining FDT allocation\n",Cleanup));}}
 if(Options && !KeepOptions)FreePool(Options);if(Copy && !KeepFdt)FreePages(Copy,EFI_SIZE_TO_PAGES(Total+4096));
 if(EFI_ERROR(S)){CHAR8 Text[64];AsciiSPrint(Text,sizeof(Text),"MAINLINE EFI S %u E %lx",Stage,(UINT64)S);Label(Gop,1690,Text);}
 return S;
}
#else
STATIC VOID MainlineDumpKernelLog(VOID){}
STATIC EFI_STATUS MainlineBoot(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop){
 Label(Gop,1690,"MAINLINE NOT PACKAGED");
 return EFI_NOT_FOUND;
}
#endif
