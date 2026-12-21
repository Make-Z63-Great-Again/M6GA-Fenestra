"""Pinned C2.01 preimages for the Item 51 native-menu/video slice.

Every runtime hook or stock table this feature consumes is pinned here.  The
Port installer hashes these windows before it commits any route; a mismatch
aborts installation with FX_INTEGRITY.  The addresses came from independent
disassembly of the unmodified C2.01 image, not from z63patch.
"""
from hashlib import sha256
import os
import struct

BASE = 0x40160000
STAGE6_SAFE_BEGIN = 0x41800000
STAGE6_SAFE_END = 0x451F9000  # 0x41800000-0x451f8fff inclusive
STAGE6_DDR_BEGIN = 0xA00000000
STAGE6_DDR_END = 0xA40000000
FX_Z63_PREIMAGE_DEFERRED = 1
FX_Z63_PREIMAGE_HOST_VERIFIED = 2
# 0xA0... DDR windows verified against stock <stock-image.bin> on host, but mutated by
# firmware runtime initialization before stage-6 PORT_INSTALL (QEMU dump proof).
RUNTIME_MUTATED_DDR_WINDOWS = (
    (0xA029988F4, 0x8),    # log.type.pc_id
    (0xA0284AADE, 0x47E),  # bl.registry
    (0xA0298ECA0, 0x230),  # geom.rec6 (Open Gate 6K plan record)
)
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
# (name, virtual address, byte length, SHA-256 of the unmodified image bytes)
WINDOWS = (
    ("menu.page", 0x403edb18, 0x34, "00bc14103c5f91003185846a0eaaafa473b32de86fe2948b4707f8b833532204"),
    ("menu.text", 0x40339f30, 0x6C, "366c1a304e32e745c6f2641d084d2c334960f26e895eb9b35d98a02f863af2ce"),
    ("menu.navigate", 0x403c0464, 0x10, "f6cefc70ffdb159bac2c5e629dd86637f8fb701a59dc51f827ffd429a3ba3d31"),
    ("menu.open", 0x403BE714, 0x34, "bf5739f4faf25b2cd21e101da8c079fc9b2426cf9b376dbcb7b899260c043723"),
    ("video.template", 0x452F5F10, 0x60, "4b67ab248b7438eeee42a4cd8f364217bba1b519db7342c58b5d3baa76b6465b"),
    ("monitor.template", 0x452F9270, 0x60, "f19c9279159817593011343589ed9ccda6a3be824e11fdda84ad4a81119ef493"),
    ("video.descriptor", 0xA028CAE10, 0x40, "d2afbf4ffe2c063348f1de6e6345d007d33784c16535129372c546988a56656e"),
    ("video.header", 0x43CB3758, 0x110, "cea1c2b5ae7e7695430e5ff03ab9c912b653489c7812f25c3ccb55ffeb3338a7"),
    ("video.rows", 0x43CB3868, 0x7BC, "16650ac7b983da0252b8039034131246899d0f7f72aad2bd25f2839e3629e195"),
    ("video.events", 0x43CB4028, 0x168, "a3fbc78a4801874178ae2838bbc085ce15a81711c0a03f83a8b0c874ffb872cb"),
    ("video.high_iso_events", 0x43CDF438, 0x5A0, "d998495b59670ef306ec65868783c70f1dcd3d780b23d8834f345089a197024e"),
    ("video.nraw_events", 0x43CDBCF8, 0x580, "34f31e7f2167d1bf36e3f6ed1c6462ecd08f7ee4e4b93523889872969d91350f"),
    ("monitor.descriptor", 0xA028C1F40, 0x40, "2b73cf684323067f199bf23709af53919cef84c823920e6f52e15ba00a4286ec"),
    ("monitor.header", 0x43B48558, 0x110, "738287a950dbd9ece76e9751f70c6aae563fd4aebad371ca9a66d1f53f26e40b"),
    ("monitor.rows", 0x43B486F0, 0x10AC, "bafa73f71b8248839a51e4f858294d5cc5538c13424c0cc2cb141c93c39af003"),
    ("monitor.events", 0x43B497A0, 0x308, "a9ac8c1a639f7d2bcf2e4b8478c77e29ecb67347eb5e627705b395e3c2cb4a54"),
    ("monitor.view_assist_events", 0x43B8CA08, 0x2C0, "961196be983a834ab7a45993aaa5b52edb45d62bc7596e15eb4db7aeb2b214aa"),
    ("setup.descriptor", 0xA028D5590, 0x40, "e9b580d506d734383f96076c9e3327f2ae80e352d72022d417a937e14e3c4ed8"),
    ("setup.header", 0x43E2A5E0, 0x110, "99087ceca3f1a9953089a5e3d3fbef336891995880499b1678f1b60bc7352786"),
    ("setup.rows", 0x43E2A6F0, 0x898, "af932d33669a7ee214cb269d24d02ba23339a5abceb542a1ed7c626fccd6f1fc"),
    ("setup.events", 0x43E2AF88, 0x190, "3b2580a7edd0d9ac093221b8c2da053a28ac5398c5ac5fc056febde539a265e7"),
    ("setup.navigation", 0x43E5C558, 0x700, "7fd517712d2fe3694cacb95e210dcf9e5d58a95e18ddcfdd042caf20629828b0"),
    ("h265.selector", 0x402FBF00, 0xD0, "63ac42f25ff7f11a87dba7679e9d4bf1411cd66f881c41b13415b68b8fb2cfa9"),
    ("h265.rate", 0x402FF230, 0x110, "bc7a095f554ab47a7ff6d0fc1e42fdcfb8fb49571392c950a6bacd88f41b0cf0"),
    ("h265.rate_leaf", 0x402FFA48, 0x28, "64e584936fb7db741cc83f0dcf4b65b4d7e35f4eff8ef76ac8d6a8ec124fd416"),
    ("h265.table", 0x42AC02FC, 0x894, "1a9dc170c4ece2b1456e504c9574320b83409b6c5ec819cf9f94c5ed0cd63be5"),
    ("nraw.callers", 0x40E67880, 0x1F0, "910eaca852d9a3333735ba18090101abc4ef643ca28604463001dbb65d5b8828"),
    ("nraw.budget", 0x40E67D0C, 0x2E0, "575d82233eed885b9770ad8c7b6d74a794b74cf78ba05a3bdc56b2a702fb93f3"),
    ("nraw.factor", 0x45501514, 0x24, "e7ffc24dceb03a023f83023118c287d551b7aa0cb8d986b15d1c72201eec2f6d"),
    ("nraw.row_copy", 0x40D22220, 0x48, "4fce09ec91289d9f42482e6006c4514cc83206a8f965bc1bb4c6bbb9f505c495"),
    ("nraw.row_table", 0x42B723B0, 0x450, "9c268a49ad67c335624fbe073f83e7ec69f3f7f00c97935cb182bde79417b34d"),
    ("desq.window_leaf", 0x411894D8, 0x64, "9328fb8fcd6ec5bf94cb9db70e6d4b19b2ab2e80146e0be227f8e4106742cad1"),
    ("desq.view", 0x40F1B700, 0x3E0, "59580540c3275e0c6c6c88930ef03c9be3e06fbb8c2a47cbfb08e6a3c79ae288"),
    ("desq.window_builder", 0x40F1E0E0, 0x90, "8454bc5f8530c5d7455f558679089e03c71fc8b9d250b11393bb2e0c8b1da73c"),
    ("desq.memcmp", 0x4163B3C0, 0xAC, "0cb8c7585dfa74d39c648a48bd35d47dc903ac1b24b8a3a82d91015cf42b312b"),
    ("desq.af_calls", 0x40394200, 0x1000, "85d017db9a1b22f8a68055cb00da76457fab80ba1065f13eafab8d81e05695f8"),
    ("desq.af_leaf", 0x40394E88, 0xC4, "2cb3f8319eb8d0ae15b06907ce9e0df46b87ff5a0c0664d3c86c476124c15d06"),
    ("desq.touch_calls", 0x4045BE00, 0x300, "0f6b47db24b83a29eb45787bac488fadf591f17c2635bf4049cf0fea78171724"),
    ("desq.touch_leaf", 0x4045C1FC, 0x260, "9c38433e098acdb36040f9980860c8ee586019a9ea600fa46b79624d18c6d33e"),
    ("desq.lit_leaf", 0x41188EC0, 0xC0, "967fd746b49384472801ce1c79bac1e6b2462dc1c7896623097406c062649c5e"),
    ("desq.lit_thunk", 0x403FF1B0, 0x1C, "eef82755636da3e36352f5ec2a7898d6c2e9bf5e8211ce3da804fb8c42b9e2f4"),
    ("desq.inset", 0x44B189A8, 0x20, "7e728493fabb84203508ff3bdfde4a098662f7af28583d5dff3cee09d57d6dba"),
    ("desq.pb_fit", 0x4074AA30, 0x1D4, "814a505960504858e63a0b39b4b25df8f99e7222e98f4a59e12c2f39e7461caa"),
    ("movie.task_entry", 0x402E23A0, 0x54, "0197820318ec8c0fb0a9a19c19a64d562d773c6a6ba4c7733f409c3fcf2a0dbc"),
    ("movie.write_arm", 0x402E26DC, 0x28, "f05a914a8393791c1167a851608659f27e984178cbc5b9d0cda2e8a59f7ca9d4"),
    ("movie.dispatch", 0x402E34C0, 0x30, "eef8648073aeaadcdd08fb6a8b945ff581f075cceab46e26a15a95fb2ea5fbb5"),
    ("movie.block_write", 0x402E4D60, 0x40, "d2040904705673bf8ffffa7dda08eb283eb4fea44935a89c6d0d2c837cf4d21d"),
    ("movie.file_write", 0x402E6474, 0x40, "274875f025951c69d06a180296dce5014aa6219b8a9843e3a497e117eed8c4c1"),
    ("nlog.nr.r115_site", 0x403B0394, 0x10, "0c24d3ca5272d665fe614c042f5aa18338b279ecbedb4bdcf292adcb6d39b377"),
    ("nlog.nr.frame_site", 0x40F10F10, 0x18, "0693ecd5a09bd62cb9ff6b7eb139c8617b07294511df46ab76fab02d79a55708"),
    ("nlog.nr.stock_level", 0x40F0C1D8, 0x20, "bdf5a8fe41400b840f1dae4222a66bb2631cc1395de98937a62c06103faf4e38"),
    ("nlog.nr.stock_frame", 0x40F1D988, 0x20, "c969db266efcf15922ecad89a8ef32adaa0eed4000b663e0ab11e29ce55e2eb5"),
    ("nlog.nr.tdnr_array", 0x4427ABE8, 0x20, "c93bb30e74695b475c824e94b212d291720d5c589a460424241d0292af5d895d"),
    ("nlog.nr.tables", 0xA02ADF38E, 0x11D0, "5f9865632a4dfbdb0611b573e7ac15687572b5e4f7aa4dfdcc48c0ce7dfbdb34"),
    ("log.type.tone_site", 0x410A248C, 0x10, "df8a9321361272a7ab8c9cd06ea834235d43b79904c3de7c002920ec1b877977"),
    ("log.type.map_entry", 0x410A47A0, 0x10, "1555c919ca17b1d76c204bf6093ff43293805eeca1aa8ad3727b53d2ea384478"),
    ("log.type.tpl_site", 0x410A1BE4, 0x18, "00c52162f1ac136fda8f61e11031d2e7a5eab9aa5cbcaf0f1c555f195fd9a169"),
    ("log.type.e4084", 0x410A4084, 0x10, "57d49fffa53ffa0e6a26aabcc84506ae2dbe0c0df7125628ebefe4fc4106b837"),
    ("log.type.e2be8", 0x410A2BE8, 0x10, "8eda154c7945090ee5841630b346a9efb3d15f9072b6614b92ffaa83e7bd5178"),
    ("log.type.curve_entry", 0x41127250, 0x10, "a69542fc1caa940b63437555657982b6e9c9fd2d8cb7e3670a71805b7f3f056f"),
    ("log.type.colr_len", 0x40CE95BC, 0x20, "dea11994b2636538160d4d3782f4854f98ad077a041f37396fd8d59d11e3f107"),
    ("log.type.colr_pay", 0x40CE9238, 0x10, "3646108c1925983b062b0d76b0bb831ec3a4e9111ef377c669fda551248d5213"),
    ("log.type.pc_id", 0xA029988F4, 0x8, "d768eb9b1039801cebfbe3731320cef6be84069892cac5161aa65952fc6b5dab"),
    ("log.type.nlog_template", 0x441D4464, 0x110, "0e5b6060975f9190eb0283935f66a799c0db7213e991c1d858cc12fc01acb82e"),
    ("log.type.hlg_template", 0x441D4574, 0x110, "6610a2af6e9813d7e29758966d9c609747342963f2f60b89f9120e7d49d889eb"),
    ("log.type.cave_log3g10", 0x416F1000, 0x800, "e5a00aa9991ac8a5ee3109844d84a55583bd20572ad3ffcd42792f3c36b183ad"),
    ("log.type.cave_slog3", 0x416F1800, 0x800, "e5a00aa9991ac8a5ee3109844d84a55583bd20572ad3ffcd42792f3c36b183ad"),
    ("viewassist.matrix_site", 0x402D8EE4, 0x10, "021edf9958ad9927f278a0a6b777f7c5c3d02d046232e46745055996f12ea3b5"),
    ("viewassist.curve_site", 0x402D9078, 0x10, "4a9c5bef21e10616286d2d173b0b43dd48b2be5f05ed3468be0fedcd9110f7f3"),
    ("photo.log.curve_src", 0x0A029E93CC, 0x1CA, "bd67d7dc9a7f0dff614beb4bd08614f78dbc21281cfbf19007cee26ec34f373a"),
    ("photo.log.curve_a_site", 0x41121670, 0x10, "e6dcb415b0dae094853b711d134dfef445dbc8869552f3267e9487211d444665"),
    ("photo.log.curve_b_site", 0x41125890, 0x10, "4fd14f36576656e2e79c731d884925cd608f94d5906333d3a32d802a6d2139eb"),
    ("viewassist.key_consumer_a", 0x406651DC, 0x60, "0c8f5e6294b8201a593030ef01b8d56f92e0ff580bfa5418378340091a4b57a0"),
    ("viewassist.key_consumer_b", 0x40665E58, 0x50, "282543ebbb6d1df1cbc972794cdb3ef1b1c214d3778b61beb2bfbd68500af3f5"),
    ("viewassist.key_consumer_c", 0x40671004, 0x50, "db5cef01e51d1917b4341d9061f506ba389850f27edef82282d34c07e642f8da"),
    ("viewassist.stock_m0", 0xA02810CB8, 0x30, "db4739794759df49cd654eddfdfd8f463e07571db423728b11724b2991e6d59a"),
    ("viewassist.stock_b0", 0xA02811E48, 0x100, "ed0cfd98a6ff0ee5db6efece90183abd82a3bcf4c460ab7665f27b4367afcff7"),
    ("viewassist.stock_pointers", 0x41876B70, 0x180, "1953d190b90e39fcfb483bd90f6e6ca84520af48e714f8aba42fcfbece9cbc7f"),
    ("bl.settings.page", 0xA0290C270, 0x60, "f19c9279159817593011343589ed9ccda6a3be824e11fdda84ad4a81119ef493"),
    ("bl.settings.descriptor", 0xA028C1F40, 0x40, "2b73cf684323067f199bf23709af53919cef84c823920e6f52e15ba00a4286ec"),
    ("bl.settings.header", 0x43B48558, 0x110, "738287a950dbd9ece76e9751f70c6aae563fd4aebad371ca9a66d1f53f26e40b"),
    ("bl.settings.rows", 0x43B486F0, 0x10AC, "bafa73f71b8248839a51e4f858294d5cc5538c13424c0cc2cb141c93c39af003"),
    ("bl.settings.events", 0x43B497A0, 0x308, "a9ac8c1a639f7d2bcf2e4b8478c77e29ecb67347eb5e627705b395e3c2cb4a54"),
    ("bl.settings.row29_events", 0x43B827E8, 0x2E0, "c6e5a95bef8d94bac0c319746b6017b56cdf06d01a597b103d4f32114095d6c8"),
    ("bl.settings.callbacks", 0xA028F6CB0, 0x28, "72469984c5be5eb574362de9d59b5b6a49eca05d6029b796e0959563fc1f9271"),
    ("bl.settings.groups", 0x42BC0E78, 0x38, "c3907f279ab8f16988b8e6da00e5f1e42d9b4fa18656b81b1c326f41e3ffbe6b"),
    ("bl.registry", 0xA0284AADE, 0x47E, "1f9d3976485ecce0a34227cd5cbd0bf48859d8a1d325f61e0273c9ad9b364112"),
    ("bl.menu.entry", 0x4053B07C, 0x100, "c6e80bf3b971db33764fa0579700c621adaf5d6fce94915850a1008ce13bfbff"),
    ("bl.menu.leave", 0x4053B39C, 0x88, "e36f60d9b18390bb2625a535d0202d9e9ecef65e221439cd7fa4d65013e4a384"),
    ("bl.menu.refresh", 0x4053D5D0, 0xF0, "ac3f0257abda8a95c237c4763a4421227e8facf286ad94f6cfd5f63889c100aa"),
    ("bl.menu.addable_a", 0x405A7C5C, 0x110, "7ea7539b75380b96a960c25b97a3e65321ae60b710b3370b1c24e2fb0d8d6089"),
    ("bl.menu.addable_b", 0x405A8B6C, 0xA0, "d4048cc4296d586ad8d0f9a20fe58b35b5ebfbdf68d0de034883b3468b026895"),
    ("bl.menu.addable_fn", 0x405A81D8, 0x50, "a533aeab5940f99eb493106b1f56c65e567aac4f3f8955a2a2753aec19fb2e15"),
    ("bl.menu.row_state", 0x403C2F78, 0x100, "9fc3642e66c45e999acbba3f999497792e32d9f3b22b816baa521a91fcc22829"),
    ("bl.menu.row_value", 0x4052C900, 0x40, "9f974e3bcd028666b75a3e58c95b986f318b5b2a125c361c3e00db827f932b00"),
    ("bl.menu.offset_impl", 0x4052E988, 0x18, "092ab930cc68a64589bf9a052cc9c42996bd06c3131f8dc1053c66999f9d9715"),
    ("bl.sensor.gain_site", 0x4116D288, 0x60, "5d759a0794d9648b82dcf11a189881c9fb10591698f9ce84064e1889259407aa"),
    ("bl.sensor.gain_fn", 0x4116D4DC, 0x94, "a174596eb52fcaa6b43f9506318ce3258e6594e725d2b19733f13fae3cc9a7f8"),
    ("bl.sensor.send_fn", 0x4116D570, 0x58, "6de20b6fb6b8de0404611943b865c8c7ed631a4c2c842f0a4505311a892fa375"),
    ("bl.sensor.dispatch", 0x4116D0B8, 0x424, "57846fd5448e75e4a9ef2d401fc6a011096038a62dcb5286312189673d150757"),
    ("bl.sensor.publish", 0x41169AC0, 0x2BC, "73c6de2e7a939d143ff93292c53486feabf9d9c5af92d46fe1e6a0e4a5a60139"),
    ("bl.sensor.exposure", 0x41169D7C, 0x388, "9295cbd16152a9dc4ce631053aa83aad5f3e26f9854e04ed85974d1459aed394"),
    ("bl.sensor.pass_site", 0x40F3F840, 0x30, "ab116beaec29526ccabc486bb78f5eadb40e1ee791b9a1e8e70f1009e1299215"),
    ("bl.sensor.pass", 0x4116A4E0, 0x27C, "ace90fc28d95a88a4ef24f9a451f7cb29b9acb03414d915c9ab210db00d17b25"),
    ("bl.sensor.start_a", 0x41167B90, 0x60, "10e5b68b19d129eb28ec52b13afb8b85cbae9d18dbbd2471f72bc703d33da625"),
    ("bl.sensor.start_b", 0x41168740, 0x70, "9e1a5e96083fad01ea95aa2533c8e15aa013c8c16d76734339399ae4aa928995"),
    ("bl.sensor.capture", 0x4116B1E0, 0x100, "f5162bca9064ab08fc77ca990acf9f12b8fe66e066cb3d80ee4bc2b5e66c8e3a"),
    ("bl.sensor.modes", 0xA02BD5848, 0x4C, "64e402e7d8f13d589722d4368ad99bc4134c7b4f479b01925e258b03358bc87c"),
    ("bl.sensor.typerows", 0xA02BC9010, 0x100, "6eb30eea536b128b9febf02fdd3d8036111954df4da04f63df7330803590d3dd"),
    ("af.subject.page", 0xA02906210, 0x60, "cd3af16ab9bf951104f998155d4728354d52398f2e8e01582968119fb8e76a81"),
    ("af.subject.descriptor", 0xA028DA590, 0x40, "0dcd94ac6897fabc81d4c8b549a952273f2220ffa64156272e788270e6056b7d"),
    ("af.subject.header", 0x43EC97A8, 0x110, "8678080998640d225ec74c50c2d80add0d68f1872ac4c88c1f8c707a9ebe46f7"),
    ("af.subject.rows", 0x43EC98B8, 0x134, "20db6918b419c8723358e230c589f34e17d1b7494a4beec993ee51dc6ceabcfc"),
    ("af.subject.events", 0x43EC99F0, 0x38, "2f3f6822a684616205302545a4a150e2459807287784c4c5454ead4854f64659"),
    ("af.subject.row0_events", 0x43F60820, 0x1E0, "02e7efbf9e4c514cb5bc32722338d4a0a50b301fda43a9b258b8266ef5d21ab1"),
    ("af.subject.callbacks", 0xA028F45A0, 0x30, "0a4c781bd451c86539033028a325c3b6d9a567b6038649ccc935645960ff5a88"),
    ("af.subject.get", 0x4061DBB4, 0x6C, "950e09b67a77369accce2afd147fe43b8f3394c9322984f8981082295dd76c63"),
    ("af.subject.set", 0x4061DC30, 0x70, "7f91e829b06424985f0f8d4f39d40e461f0043512711d9fff04ed246e6053c6e"),
    ("af.subject.map_ids", 0x42BDB544, 0x1C, "92f267e3829c8f145fc4be59c5994978693e89ed0b46270fe7ad62f2b7ac34d1"),
    ("af.subject.map_pairs", 0x42BD9AB8, 0x38, "b178db8752a0dfcddc933539db42652433bc17f51f1d88ec77c4a0d3923dfae9"),
    ("af.area.page", 0xA029060F0, 0x60, "954967584e3764021c49657864f5f9dbbd8e2f53ffa90bf08f659b87f08cf97d"),
    ("af.area.descriptor", 0xA028DA4A0, 0x40, "0c10baf1456cb4af949e78e81127087672e4cbd97887b23caacb94f05b80ecaf"),
    ("af.area.header", 0x43EC8EF8, 0x110, "9fb19f9497d02c1182c5086e2aaffd00f417c62515ed8281527bdad61a46473d"),
    ("af.area.rows", 0x43EC9008, 0x210, "80ac8b806f69314c79eb10b0e1b5adf4856881610bfe88fd3e909aa59efeba83"),
    ("af.area.events", 0x43EC9218, 0x60, "0c549dff1e3a2b3bd643d13ce2e45be8f70717372902752eecd9d1d78fa71abe"),
    ("af.area.callbacks", 0xA028F4528, 0x30, "7e26cbc5630111dc1937c4587320625b07b6793eef4c07f15afb1afca45121ae"),
    ("af.area.get", 0x4061D214, 0x17C, "c623e92d1c08efa5f00a5582815f0cfed85c7ceae1972dd0b6f751bfd4b0f550"),
    ("af.area.commit", 0x4061D3B8, 0xC0, "4d1550a0464edf34de6193277abcc8bcca21d97e797e607d4f17cf3c1792f6a9"),
    ("af.area.map_values", 0x42BD9A60, 0x58, "e8728b2d608c0be4d421d062f7f2a58f83970f70cd7c46d0a45c0c66346e99e4"),
    ("af.area.jump_table", 0x42BD7D7B, 0x0E, "582cf064d7108c32f92948989438d0dad1961dd8c28717768120d103aac46525"),
    ("af.gate.photo", 0x4047C9DC, 0xA0, "aefd0241525c8f59092f7a235739db2ee8da2ea21b068ca922f511c99b761319"),
    ("af.gate.video", 0x404B0A14, 0xA0, "2fd4d9f73f64bf34200b44ff62613d415fc27df50ab610cddaff610ffba1161a"),
    ("af.gate.context", 0x40509BDC, 0x5A0, "dbf895019bc9ddcf31d938a1991fa6842bd92a40ef03cc6ce1ec8d29e54dec73"),
    ("af.gate.setting_get", 0x403FFCD0, 0x04, "46ddad87c3894407756c6f2563431fa6563d5a8dad4e12ec7dce2b0c04c308a8"),
    ("af.gate.focus_helpers", 0x403B42B8, 0x60, "610c7c292dba419397b4853633c69033db3764d6a4fbf7c0b14499deecb699f4"),
    ("af.gate.subject_off", 0x403B6A34, 0x20, "bf78f995de7960f0f7e6e8d48e63c9a83bd4aa5bd593f91c5960d646d0080e4f"),
    ("photo.page43", 0x452F0B70, 0x60, "1fc9d39dcca115ff50f31f5fcb695bd4adbc8f093d34f669c0a6f1c288dedc35"),
    ("photo.page44", 0x452F0BD0, 0x60, "2c11831dfa7168a5a382309bf079433963cb9ada709098d9db84b3f910b54a3b"),
    ("photo.page45", 0x452F0C30, 0x60, "2a6e6ff4ff486fe8c67974c2051e6015ada884317ad94f855c68f2915419b609"),
    ("photo.desc43", 0xA028D8560, 0x40, "8e7353de64758e47f00f384b294318b146417ff7fcaa10f84e025b2fe69b16e0"),
    ("photo.desc44", 0xA028D85B0, 0x40, "cad4d53df66a61e20cb5a4a99597deb97a866651d5276160d669d65aa964cbfb"),
    ("photo.desc45", 0xA028D8600, 0x40, "4e9e7af0a583a2d423a7368a1529c97feac052b61e6fdcb7e7122381157184bb"),
    ("photo.cb43", 0xA028F3808, 0x28, "994ecbd90f0488c5fff80d2770d62b5ce6bb542774c8f6a1f7a8bfd25aad823f"),
    ("photo.cb44", 0xA028F3830, 0x28, "ad36584cf169ec47f87a9144a9ac59157bc659be85030eeb7edbcf0c9523d84e"),
    ("photo.cb45", 0xA028F36F0, 0x28, "f37c439b1e5898177cdce9ccc12b941e8d5abbbd963da30a25c6e1c1829757a3"),
    ("photo.rows43", 0x43EABDF0, 0x58, "2f2eacb3008f0fda573ddace57aef845d6dc07d06f26c67ab2b58e0f1df62487"),
    ("photo.events43", 0x43EABE48, 0x10, "344cc5c50c2a0eabd61b4ec5e7e3d1c7b84864b7b193eb45bb91ebd41719a7c2"),
    ("photo.handlers43.alert", 0x43F0A920, 0x240, "0c506468a6c5ba562258ad9613752c45437a668eaa48f10863aa7ed25826ceaf"),
    ("photo.rows44", 0x43EABFAC, 0xDC, "e93626c4fdc75dcc154c6a50776c7bc254f6318a84a59355e5c1312b8de96f5d"),
    ("photo.events44", 0x43EAC088, 0x28, "635d7faa4b8d4bc3eb7d07282de5e75aaccb823ddfcceaeaea4e0670f117f03d"),
    ("photo.handlers44.all", 0x43F0AB20, 0xB40, "b259f1115b21998b7906bc284246369a38d01514c63dcae241e9264d665c8633"),
    ("photo.rows45", 0x43EAC28C, 0x58, "dccbe5e99d5855c63f767312cd6734e011bd4ffa4590789fa5867b71d74f03b0"),
    ("photo.events45", 0x43EAC2E8, 0x10, "9cc3707dd1a36d2167576b91d884e2c2939cd682687f0eb2826198498414e794"),
    ("photo.handlers45.sdr", 0x43F0B660, 0x240, "f048d543bad0198f48fd4ff171d95fa11804bdd2a0e065257e3323c2790aba98"),
    ("photo.setting_get", 0x403FFCD0, 0x10, "935eaeffe661b037a4c6c6773b73176ad1ec8c128c1839df5cc3511b94250f7a"),
    ("photo.setting_set", 0x403FFCD4, 0x10, "3ba471075950703ee1d8bfc060ae047b0af5b4e1bff09d9ef7fe437c5a5c7a9b"),
    ("photo.setting_leaf_get", 0x410DF0BC, 0x40, "6992664e6312352623f9a88d35b3502d0b21c594a193d108f47d8d1def8e2041"),
    ("photo.setting_leaf_set", 0x410DF3D0, 0x40, "076cf6228fab5eff112da27f4bd6deba9b9bb442b17ecbdb3d2ffc960bbb352e"),
    ("photo.ui_find", 0x403C07B8, 0x40, "d57e348bbd3817d1d97bf46fb250d00fc14782cae5705dc2a8c00b9d49ff6fc3"),
    ("photo.ui_select", 0x403C2F78, 0x60, "9ef09dcdcc597af391dacd60262b71d037fa3ec2d98a032d53043e55eb10bfe7"),
    ("photo.ui_state", 0x403BF168, 0x10, "c153694ae4309aa81d65f35654d6b6b100b4d9d93573b9db81e982ec5313fb7e"),
    ("photo.ui_item", 0x403C0F8C, 0x50, "ec2a26c04bdc4d427bb5838f55ac5c0f6be973c78cfc45fe8e38dc047b24f0d9"),
    ("photo.ui_focus", 0x403C0FFC, 0x50, "57dbfc1491b01ffedcac350b2f8464d9996998ab76a625a1382b8a97ae69325f"),
    ("photo.ui_back", 0x403C32C8, 0x60, "e206a55d12d2aedf1a1a95d08d7c9849207bff4fd02cccd4254616550b285a60"),
    ("photo.ui_enter", 0x406087A0, 0x90, "7b0f3e7ddf39a98673285715578fbb94859efc001eea22a83ad02d37e8fb38cb"),
    ("photo.nef_compression", 0x40721A98, 0x130, "952268876be84ef443af753943666b52829fc25d107672cca226663e013bd32f"),
    ("photo.nef_quality", 0x407220F0, 0x200, "aa7c4b27f4e96b902922fc3f37cf8f6b76d71ad93e294cad16637008396a22f0"),
    ("photo.xmp_template_a", 0x44B8F630, 0x238, "cddae638bb9f3153ab12e2cfbd895182e3c805c86b2ab94901906ea0c938f671"),
    ("photo.xmp_template_b", 0x44B91DF0, 0x238, "cddae638bb9f3153ab12e2cfbd895182e3c805c86b2ab94901906ea0c938f671"),
    ("photo.nef45_leaf", 0x4071D868, 0x100, "a3708501968092656e83e769f10122591001717a0eb099955b3a57685cdde4a3"),
    ("photo.nef0b_leaf", 0x4071B0C0, 0x100, "d0829588f2028fa1d1afa914abf03e2f9b0ced24dd51730210ed7d70da380cda"),
    ("photo.nef_xmp_leaf", 0x40718C3C, 0xC0, "e9f0c940605bbdeb8b1fab38b83df8cab6c43001aa109403c094be5b8881a85f"),
    ("frame.page", 0xA02909450, 0x60, "d2019e905b5a3ee23f45ee8354377d7d048afe63d6de7481be8a6888de579906"),
    ("frame.descriptor", 0xA028CB270, 0x40, "df0f934b17420975a23ca9d9b375a4644a5bbdc48af774e716b848946d02523d"),
    ("frame.header", 0x43CB6138, 0x154, "1143e762b87aaf0d31c620b1ac1e65acba5337c392c1cb07eb9f08edebbe03ae"),
    ("frame.callbacks", 0xA028F5900, 0x40, "0e8fe3a80dc791b6776377022451f0ee599be2295b5339ab5b10c47f593acd7a"),
    ("frame.init", 0x4058F68C, 0x5A0, "3c4c1789ca00ddbd0b9cf95925bff8c8d5f85bb4936e72512c197c9cd78f9f09"),
    ("frame.rows", 0x43CB628C, 0x15D4, "4a84063666ec5eac5c66701a5b418b313ada806b283b7e380e205e2249b27dbd"),
    ("frame.events", 0x43CB7860, 0x3F8, "70f3002184d866aac7dab5a9752583732d44ff8c9c481b0ddad4177d68bdbf66"),
    ("frame.table", 0x42BD02DC, 0xBE8, "eee87c4a31749bf085ad72685998530670263588348304e7507a620b250405cf"),
    ("geom.plan", 0x4105D07C, 0x300, "32966da10663456041e1a25840686b999643e277b2365667b01a190bd41162f9"),
    ("geom.rec6", 0xA0298ECA0, 0x230, "6f38fd7938adf6e82aebac48eb4be1d439b8229d084c9a0ebed54be8c242ddba"),
    ("geom.rec4", 0xA0298EEBC, 0x230, "cc4117e6496a627f51534757757d87b73a5c3ac231d4490c8c3903c7e78c2b5e"),
    ("geom.blocks", 0xA02BC8070, 0x40, "0a3dd1fa5c6be4ab9ef0656887ed10cb59820877b4fea5e4784758880f9db45f"),
    ("nraw.header", 0x4109E61C, 0x1F00, "5ee1c6abc90386c7d4b5f29f040d67f16f25c8cd9c3a800cf41edf6a02e85d2d"),
    ("nraw.header_calls", 0x40E7A0C0, 0xD0, "d8ab8e0ce944bf76d75e3d0266691e2790e70fc43ff1b173752855979a189d5c"),
    ("imenu.strip", 0x404802F8, 0x2A0, "af6d3ea1c008d55bfdaf9de9f504a00c70053efe395eafc3746ec415fdb09eac"),
    ("imenu.title", 0x4048699C, 0x120, "4eb51dbb3c23f7e032f1fee33ec74c202675b0644c3397a2cd42fcfecfef928f"),
    ("imenu.dial", 0x40505CC4, 0x350, "1f4be27fe0668309b9e73ec9f729d52c73a06426930e54b317040aa696f89a11"),
    ("imenu.match", 0x40506010, 0x240, "00310db7f51a26f4ad7ae79c8de6db203c95af2523b8140bd97a46c2d4e7fc72"),
    ("imenu.prev", 0x40504C14, 0x100, "228224253a296e019941dcaffadd1a2b91bcafa107db92a97c9bda069c2caca9"),
    ("imenu.next", 0x40504C88, 0x100, "12fbffe073985e818b758ff181bfcff339265202f8ded499cefc2046513ac931"),
    ("imenu.tables", 0xA028C00AC, 0x88, "a0859e476ac226ab264a4d92f6d19cac4040fbfe67d9d208000d805722634048"),
    ("imenu.conditions", 0x43AC81B8, 0x44, "a72bb999836793ef02aa31cacc5fd7a532b4490032b9f36a4736ef4f75e08bed"),
    ("geom.applier_call", 0x40F681C0, 0x60, "d713161c6f52fe521e3c74c7a0403837f8a8060318a5e81a780d58718e775089"),
    ("geom.sens_setup", 0x410AD780, 0x60, "052a4166c42a95666a49e71a87a97024fad768e31db43301908591536f4b7b5f"),
    ("geom.dims_fn", 0x4105B32C, 0x40, "8fb113e0d4740a6a7dfa5b309f0b272fad9c3a1d3289a8516b63ae8f91c0efe5"),
    ("geom.dims_calls", 0x4105B2C0, 0x2A4, "c1302dceb529a4511993f324036ac22647b8dcc29e89585d39c3fc1dd0deaa41"),
    ("geom.size_fn", 0x4105D550, 0xE40, "f21b3d25ea1c23dab1dd8398989ab035cfb8d8dfb5fb97c2b4f0ed3560a91ee2"),
    ("geom.leaf_eb40", 0x4105EB40, 0x80, "e99b8ccfd91a4706cdd6a4910d93f365c8bb6b7f6d44dd9567b4889171f9989c"),
    ("geom.leaf_ebc0", 0x4105EBC0, 0x78, "b9503642c8cb5c77b81ae745f884017d2e898aad22b4d8dad64f3004806d7fbc"),
    ("geom.leaf_ec38", 0x4105EC38, 0xC0, "7b3632bf723b9710d39d84f6fa062b12dfe6172f66d28daf4ac3178d39af7499"),
    ("geom.leaf_ee00", 0x4105EE00, 0x200, "9839efc21b51f3371f6a6c680c2f58d1c4141e8fd199dd367b3ae34fc0ab5473"),
    ("geom.classify", 0x41175E5C, 0x100, "9e393635c346d6de46981c02fce43654dca3fbade9ba7280c8ffa9be47627a11"),
    ("prores.type", 0x40D22B40, 0x60, "5bfa3d32d824a4fff72ae559b5a8669f7fe2bddfd1405afe64f2ffe0faa55a7b"),
    ("prores.template", 0x40CEFD1C, 0x40, "55669e8d23b763fdc41e3316dbaa2d0a8b10c50fd47a3ccf0de5233ba0262b60"),
    ("prores.fourcc", 0x40CEB2C0, 0x38, "294d0a2fea141ce9b4c2a566f9d49c07e5be67ba4228d8ef26d2035717cd5913"),
    ("prores.nctg", 0x40707038, 0x80, "d10be1f0c78c4600041ef4a0dd57ba3d30a121a8c8feee19d15a799c70b19e0c"),
    ("prores.nctg_ptr", 0xA02993530, 0x8, "e52651d4d70f241476fe5876dfd59de34087e00edf2c314ffd9006cd0e8539a9"),
    ("prores.row_copy", 0x40D223B4, 0x48, "164837939186dafe24e378759bd14bdfb927929cb5732a9a8702cd9c4ccd6455"),
    ("prores.rate_table", 0x42B72828, 0x120, "c8d7af68d0eeb3196ecf3a453850442d0522940078923ebd8361189b24a11c61"),
    ("stock.frame_row_state", 0x403C2F78, 0x40, "9e9e9ee093c63160e16d958189d740b4253c113178f9b7bad162a74d350427d9"),
    ("stock.frame_cursor", 0x403C0F8C, 0x40, "993dfffcf06e027cd9d392682631feaae2ec4c92afebcb303327aa826955eaf0"),
    ("stock.frame_mark", 0x403C0FFC, 0x40, "c4b22aa34251121e5d3207a579f626cad1d31bcd9c6594d56e2e5d06a703815c"),
    ("stock.frame_lookup", 0x403FEFE0, 0x40, "43be75e09d4a7d3207a7ead982e42330d2b95ead67821f58982862c9b8b6fc45"),
    ("stock.imenu_strip", 0x404C5E28, 0x40, "8e5072105c3302fc49f3b2ab4bd372cd1504f1ce41c86f1bef4e3eb90265666f"),
    ("stock.imenu_labels", 0x404793E4, 0x40, "9da8ace3d100ad17048ca66dcfad2b06ebae6a8257b7084566a483133825a9a3"),
    ("stock.imenu_apply", 0x403FFCEC, 0x40, "fb32159e04188fefc6e445814e572a9e653d39944b254da411f1960cb62e40c3"),
    ("stock.imenu_bind", 0x404054FC, 0x40, "0c66884d3a3834bde3afd0da6092794d71345352ab0e711b892832ccbf7993c2"),
    ("stock.widget_clear", 0x40405598, 0x40, "2b82161f5f2865d3b0d3b8ff2ba3c2a5f1748dcba477974fe8b31f02e66784bd"),
    ("stock.widget_set", 0x40409F44, 0x40, "bc5e535fb004f41787ca8bd33fb9288aac589a5f5f892e687937aec5245dd675"),
    ("stock.text_store", 0x404066C8, 0x40, "f8c2e42bacfe24ba90963b0440b389564504cc433cecfed5c930151b1bd21fc3"),
    ('movie.card_guard', 0x402e4000, 0x40, '21fcfb73de59dc22b2e85d9b6d4ad4e5ff1330e98db48382ff35f7de778c2a9e'),
    ('movie.suspend_xlate', 0x402e4bc0, 0x30, '59bfe4f3392a1063a1389e4199af2301e6fa94a063d7714f3cf829d27f6c1494'),
    ('movie.flush', 0x402e6318, 0x48, '80940b684e2ed36f966ede401409685649fc11a4583dea831ec55cb20307d723'),
    ('movie.exfat_open_core', 0x40905b50, 0x290, '1516549b52a820698c975a61331129f23730323edddd4e2e3fc8bc9e889896c5'),
    # e-VR msg10: the 6-axis block lands at evr_obj+0x1210..0x121A just before
    # the gyro hook site. Pinned so a firmware that reorders it fails closed.
    ('gyro.evr_msg10', 0x4102533C, 0x160, 'c88f903a3278149b7d8cad2526423c239800c77f5c2bde60b91c9b8e4fa8625d'),
    ('movie.exfat_open_thunk', 0x40905b48, 0x8, '26fa37bf7724a47bf544e2e4dea3c72d9f210f4551e5edfc0c405de106fd3484'),
    ('movie.exfat_create_thunk', 0x40905de0, 0x8, '6dfd54a5991b99e449e1c3ad2a633507d96715adba906ade038bce7fb6d6d6de'),
    ('movie.close', 0x402e6240, 0x48, 'bcdefac99c065467db368c8bec36c881cfe7d1a3990e63232c3977058d5a05f3'),
    ('movie.sync_guard', 0x407610e0, 0x40, '73f492958d267bfa81c643f88d65bdc3f9aa16e19ce4e1116c071348a31effcc'),
    ('movie.sd_wp_probe', 0x402a2f88, 0x40, 'f06205121e49472873c6aed54be587ae1385d42ee1a405fe989659e1b87deebf'),
    ('movie.pool_alloc', 0x40d32d00, 0x20, 'f7104117ec5b0562721b34ab1f33e57a167c507d94a1731bdf2210937cec0318'),
    ('movie.media_check', 0x402e40a0, 0xe0, '3197c2303afcc3c6558644011fc02d5d7d9b0e576df7923e781eb6595e965774'),
    ('movie.remount', 0x402e62d0, 0x48, 'c4fcb825f22b8ea72c27c54a075fbd4d2ed15deb5841fc73659cc72b557ebe03'),
    ('thermal.sample', 0x4041237c, 0x214, '6d436712b82123d299eaf6175f0b9b3cc0c1711efd21a48808be0d5da0edf1b8'),
    ('thermal.sample_init', 0x40412590, 0xb8, '342bad6483097d8b09641077a53aa4e5a2b42924fbb1b7458ba404d1e1b89349'),
    ('thermal.display_log', 0x40428738, 0x5bc, 'a4756b34eee4b2c0b81874875d27a83691b0abb2a1407a68f1e28724c8b94e9f'),
    ('thermal.threshold_query', 0x40c8e4bc, 0x12c, '73a9761c90051d90821348518dec941e54df6c42e33ae733727e7e1e916f1525'),
    ('thermal.sensor_read', 0x40c8e5e8, 0x7c, 'add62cf083c3ce03a64c39f4a4fac24b439b72d5d2ec8a0ffb9b3f278eccd875'),
    ('thermal.sensor_calib', 0x40c8e854, 0x48, 'b005a6171acb0d358950b80439cefc8b7dce66102690dcc6b2c5239e97188030'),
    ('thermal.threshold_compare', 0x40c8f334, 0x60, 'd423fdfd513129c43da4c138b2058613d113eb553d85c079afb79f66ea232499'),
    ('thermal.threshold_compare_2', 0x40c8f42c, 0x40, '6bba0f1a9fd70a6b2c0c26a09dc834a9303128fb9a5f8cd0391eb318cbead5eb'),
    ('thermal.threshold_compare_3', 0x40c8f46c, 0x5c, '9b0098c4f92acf4669b887ae41cd5c6954093d2360247d12bb90e178b9333c72'),
    ('thermal.threshold_compare_4', 0x40c8f564, 0x5c, '5e115dd6b17bf24e27733b3d033dac7f3691368916b09c62ae83a0a247ac1390'),
    ('thermal.threshold_compare_5', 0x40c8f668, 0x40, '391fe21fa0006baa6e9e2c1a6c8387a2f1bbb2426ff3d7394ee5edac63ad4601'),
    ('thermal.event_dispatch', 0x40f638c4, 0x19c, 'a86453f94b1212bc4275ca1a700c4d19865a839740a96c95d395d3124990ab2d'),
    ('thermal.monitor', 0x40f5c6b4, 0xe8, '94047094579307cae284c927ba76099a7f04805689dad95372c9aa127b68f2a3'),
    ('movie.request', 0x40f8d514, 0xc5c, 'f950a8aa14d0aa5164e4f861df70dacbc765a3c85dcab21e2f7e9ea6164e1060'),
    ('movie.stop', 0x40f8e518, 0x154, '030a9077431fd3cc7fdc13cacb77c1eae0816f36709026984b915d6eaa203179'),
    ('movie.exfat_media_check', 0x4090cbb4, 0x60, '2eedbce73ec5b21c6aacb96f196d69058f47c0376dc8a201f4846c6cb08d1452'),
    ('movie.exfat_remount', 0x40906acc, 0x6c, 'eb0055c0755a676207a9cb16ca245febd9d45a1c283146c8ccee2bfe49302521'),
    ('movie.exfat_recover', 0x40906b68, 0x84, 'c2a58402d63308a2797ae30444cdaeb39c8dc3629fc5901d11c9e2ac20522c32'),
    ('movie.exfat_flush', 0x40909144, 0xdc, 'aed2834e0f072474d34956758b3ee0bcf575a1bf9c27bf2aa141dfa3048faa20'),
    # Nikon Z6III C2.01 SDR HEIF route + encode-chain call sites (<stock-image-sha256>).
    ("sdr.descriptor", 0x410402B0, 0x1A0, "f56f4aaa9223cd9c6c79ae4552f78c0ff56401e0af517055b30e758aef31b4a9"),
    ("sdr.capacity", 0x4103F5D8, 0x1C0, "4bfeb936829f55d649319b9ebbcd77d8225a96e1007086af33256f733cc93964"),
    ("sdr.admission", 0x41051880, 0x80, "a60b25dbf213ab91b3be034a98702f48d8f728bc29b9e87956fdb03a33cf7462"),
    ("sdr.ctx_copy", 0x41051C40, 0xA0, "16f425dc6470f9f722ba6573c3f78197936506c00e133063f4cbec25166ae7f8"),
    ("sdr.dcf_type", 0x40E818A0, 0x278, "bf32715ccb8c80944fbb2f31d9a1466a5fb39793f30ba6534d6c4367b51f1293"),
    ("sdr.naming", 0x408BC518, 0xA8, "c697e103e56fad5d0c38c279657a0ad894ddd9b56b3368662479e16a84dd0322"),
    ("sdr.hif_suffix", 0x442763D0, 0x4, "cf50e24458b55004191b248141274e3b7c4c392b5d2e5d153e1d7d235028fe57"),
    ("sdr.dispatch", 0x40E91E44, 0xA0, "3a80a1edca42d3155ea5e72a285e33db7ac3ca961800da8c65ac30eb4de16641"),
    ("sdr.job_entry", 0x40E940D8, 0x168, "3b5c92742184b88ecf2eda2be5df131ec93aa36fc7064c0ed894ddf48375f2c8"),
    ("sdr.job_dispatch", 0x40E5FAE4, 0x100, "926a1843580327ec1d1a547ac10c9ef665e0f58a24695b9d505b7a84775c23f9"),
    ("sdr.worker_loop", 0x40C9662C, 0x2C4, "a9f1349fe379427377a63162ffb7fdd48c0cf490b47a5258f43fdbd1ebc59f8c"),
    ("sdr.encoder_step", 0x40C96DAC, 0x1C0, "d3193dda7ab0268fcd3f98dfc947030c3219c64ea1b1ca2e5d308d8a9d0704c5"),
    ("sdr.submit_dispatch", 0x40C41C40, 0x60, "c9363d69c16469c1ad4a7818722ae75daf21bc1c316a83bcc9e5916e76d3805b"),
    ("sdr.submit", 0x40C537D0, 0x220, "67d33c18f2f4ead4676e08a66897cbdcd1a6e85ade1235bb68d635ff957602f6"),
    ("sdr.stream_copy", 0x40C964D4, 0x158, "48a29a86d9985b8fa68ffc83d0e414c3f6c5a6ea225f098385c9b6669e4ea1e0"),
    ("sdr.copy_wrapper", 0x40E5FEF0, 0x40, "c15cf1138039d3a51659405ddc76cee23cbdc4a98d72ed3d63286d7a0dfbaef5"),
    ("sdr.bmff_init", 0x40CCF56C, 0x6C, "03085b635979cdd4608368798009299bdc2fb5016e25c6af9920525d12b3d1a8"),
    ("sdr.bmff_add", 0x40CCF5D8, 0xA0, "76f8bb7ce56cfe9346e082496301d8bc43c127df950d469c0d1245e95de767b9"),
)

# (name, site address, original instruction word, branch target, link)
SITES = (
    ("menu.page", 0x403EDB18, 0x7100181F, None, False),
    ("menu.text", 0x40339F30, 0xD29F3108, None, False),
    ("menu.navigate", 0x403C0464, 0xF81D0FFE, None, False),
    ("h265.selector", 0x402FBFCC, 0x144CFD7D, 0x4163B5C0, False),
    ("h265.rate", 0x402FF284, 0x940001F1, 0x402FFA48, True),
    ("nraw.primary", 0x40E678C4, 0x94000112, 0x40E67D0C, True),
    ("nraw.secondary", 0x40E67A4C, 0x940000B0, 0x40E67D0C, True),
    ("desq.window.view", 0x40F1BAD4, 0x9409B681, 0x411894D8, True),
    ("desq.window.frame", 0x40F1E160, 0x9409ACDE, 0x411894D8, True),
    ("desq.stop.event", 0x40F6E398, 0x97FFD0F4, 0x40F62768, True),
    ("desq.mask.a", 0x40F1B7F0, 0x941C7EF4, 0x4163B3C0, True),
    ("desq.mask.b", 0x40F1B880, 0x941C7ED0, 0x4163B3C0, True),
    ("desq.af.0", 0x40394324, 0x940002D9, 0x40394E88, True),
    ("desq.af.1", 0x403944FC, 0x94000263, 0x40394E88, True),
    ("desq.af.2", 0x403945F4, 0x94000225, 0x40394E88, True),
    ("desq.af.3", 0x40395064, 0x97FFFF89, 0x40394E88, True),
    ("desq.touch.0", 0x4045BE6C, 0x940000E4, 0x4045C1FC, True),
    ("desq.touch.1", 0x4045BF3C, 0x940000B0, 0x4045C1FC, True),
    ("desq.touch.2", 0x4045BF54, 0x940000AA, 0x4045C1FC, True),
    ("desq.touch.3", 0x4045BF60, 0x940000A7, 0x4045C1FC, True),
    ("desq.touch.4", 0x4045C0A8, 0x94000055, 0x4045C1FC, True),
    ("desq.lit", 0x40394368, 0x9401AB92, 0x403FF1B0, True),
    ("desq.pb.0", 0x4074FDD4, 0x97FFEB17, 0x4074AA30, True),
    ("desq.pb.1", 0x4074FDEC, 0x97FFEB11, 0x4074AA30, True),
    ("desq.pb.2", 0x4074FE04, 0x97FFEB0B, 0x4074AA30, True),
    ("desq.pb.3", 0x4074FE1C, 0x97FFEB05, 0x4074AA30, True),
    ("desq.pb.4", 0x40750880, 0x97FFE86C, 0x4074AA30, True),
    ("desq.pb.5", 0x40750898, 0x97FFE866, 0x4074AA30, True),
    ("desq.pb.6", 0x407508B0, 0x97FFE860, 0x4074AA30, True),
    ("desq.pb.7", 0x407508C8, 0x97FFE85A, 0x4074AA30, True),
    ("movie.write_arm", 0x402E2704, 0x94000F5C, 0x402E6474, True),
    ("nlog.nr.r115", 0x403B0394, 0x94013E4F, 0x403FFCD0, True),
    ("nlog.nr.frame", 0x40F10F10, 0x9400329E, 0x40F1D988, True),
    # Join points after every stock select path (dev 0/1 table and dev 2/3
    # variant table) so a custom table reaches all four caller combinations.
    ("viewassist.matrix", 0x402D8EE4, 0xD289C508, None, False),
    ("viewassist.curve", 0x402D9078, 0xF9400135, None, False),
    ("bl.gain", 0x4116D294, 0x14000092, 0x4116D4DC, False),
    ("bl.publish", 0x4116A0D4, 0x97FFFE7B, 0x41169AC0, True),
    ("bl.pass", 0x40F3F858, 0x9408AB22, 0x4116A4E0, True),
    ("bl.start.a", 0x41167BCC, 0x9400153B, 0x4116D0B8, True),
    ("bl.start.b", 0x41168780, 0x9400124E, 0x4116D0B8, True),
    ("bl.capture", 0x4116B2AC, 0x94000783, 0x4116D0B8, True),
    ("bl.menu.row_show", 0x4053B150, 0x97FA1F8A, 0x403C2F78, True),
    ("bl.menu.row_value", 0x4053D68C, 0x97FFBC9D, 0x4052C900, True),
    ("bl.menu.offset", 0x4053B420, 0x97FFCD5A, 0x4052E988, True),
    ("bl.menu.addable.a", 0x405A7D2C, 0x9400012B, 0x405A81D8, True),
    ("bl.menu.addable.b", 0x405A8BAC, 0x97FFFD8B, 0x405A81D8, True),
    ("af.gate.photo", 0x4047CA6C, 0x9402345C, 0x40509BDC, True),
    ("af.gate.video", 0x404B0A9C, 0x94016450, 0x40509BDC, True),
    ("photo.setting_get", 0x403FFCD0, 0x14337CFB, 0x410DF0BC, False),
    ("photo.setting_set", 0x403FFCD4, 0x14337DBF, 0x410DF3D0, False),
    ("photo.nef45", 0x4071D868, 0xD10103FF, None, False),
    ("photo.nef0b", 0x4071B0C0, 0xD10103FF, None, False),
    ("photo.nefxmp", 0x40718C3C, 0xF81D0FFE, None, False),
    ("frame.cursor", 0x4058F824, 0x97F8C5DA, 0x403C0F8C, True),
    ("frame.mark", 0x4058F834, 0x97F8C5F2, 0x403C0FFC, True),
    ("frame.row.50k6", 0x4058F914, 0x97F8CD99, 0x403C2F78, True),
    ("frame.row.30k6", 0x4058F930, 0x97F8CD92, 0x403C2F78, True),
    ("frame.row.25k6", 0x4058F94C, 0x97F8CD8B, 0x403C2F78, True),
    ("frame.row.24k6", 0x4058F968, 0x97F8CD84, 0x403C2F78, True),
    ("frame.row.504k", 0x4058F9D8, 0x97F8CD68, 0x403C2F78, True),
    ("frame.row.304k", 0x4058F9F4, 0x97F8CD61, 0x403C2F78, True),
    ("frame.row.254k", 0x4058FA10, 0x97F8CD5A, 0x403C2F78, True),
    ("frame.row.244k", 0x4058FA2C, 0x97F8CD53, 0x403C2F78, True),
    ("frame.row.h8.30", 0x4058F850, 0x97F8CDCA, 0x403C2F78, True),
    ("frame.row.h8.25", 0x4058F86C, 0x97F8CDC3, 0x403C2F78, True),
    ("frame.row.h8.24", 0x4058F888, 0x97F8CDBC, 0x403C2F78, True),
    ("frame.row.h10.30", 0x4058F8A4, 0x97F8CDB5, 0x403C2F78, True),
    ("frame.row.h10.25", 0x4058F8C0, 0x97F8CDAE, 0x403C2F78, True),
    ("frame.row.h10.24", 0x4058F8DC, 0x97F8CDA7, 0x403C2F78, True),
    ("frame.select", 0x405938F0, 0x97F9ADBC, 0x403FEFE0, True),
    ("af.family.0", 0x4104F610, 0x94003743, 0x4105D31C, True),
    ("af.family.1", 0x41050544, 0x94003376, 0x4105D31C, True),
    ("af.family.2", 0x410506DC, 0x94003310, 0x4105D31C, True),
    ("af.family.3", 0x410508B8, 0x94003299, 0x4105D31C, True),
    ("af.family.4", 0x41050C70, 0x940031AB, 0x4105D31C, True),
    ("af.family.5", 0x41050CC4, 0x94003196, 0x4105D31C, True),
    ("af.family.6", 0x41050DBC, 0x94003158, 0x4105D31C, True),
    ("af.area.get", 0x40F18D14, 0x97FFCCE7, 0x40F0C0B0, True),
    ("af.grid.0", 0x40F0FFE0, 0x940061B3, 0x40F286AC, True),
    ("af.grid.1", 0x40F19690, 0x94003C07, 0x40F286AC, True),
    ("af.grid.2", 0x40F1A324, 0x940038E2, 0x40F286AC, True),
    ("af.grid.3", 0x40F1AA7C, 0x9400370C, 0x40F286AC, True),
    ("af.grid.4", 0x40F1AC60, 0x94003693, 0x40F286AC, True),
    ("af.grid.5", 0x40F1AD44, 0x9400365A, 0x40F286AC, True),
    ("af.grid.6", 0x40F1BE68, 0x94003211, 0x40F286AC, True),
    ("af.grid.7", 0x40F1C73C, 0x94002FDC, 0x40F286AC, True),
    ("af.grid.8", 0x40F1C8A0, 0x94002F83, 0x40F286AC, True),
    ("af.grid.9", 0x40F1D6B4, 0x94002BFE, 0x40F286AC, True),
    ("af.grid.10", 0x40F1E9B0, 0x9400273F, 0x40F286AC, True),
    ("af.grid.11", 0x40F1FA28, 0x94002321, 0x40F286AC, True),
    ("af.grid.12", 0x40F1FB44, 0x940022DA, 0x40F286AC, True),
    ("af.zoom.0", 0x4048EEC0, 0x97FDC384, 0x403FFCD0, True),
    ("af.zoom.1", 0x4048F0DC, 0x97FDC2FD, 0x403FFCD0, True),
    ("af.zoom.2", 0x4048FA8C, 0x97FDC091, 0x403FFCD0, True),
    ("af.zoom.3", 0x404905D8, 0x97FDBDBE, 0x403FFCD0, True),
    ("af.zoom.4", 0x40429BEC, 0x97FF5839, 0x403FFCD0, True),
    ("af.bounds.0", 0x403970EC, 0x940000AE, 0x403973A4, True),
    ("af.bounds.1", 0x4042500C, 0x97FDC8E6, 0x403973A4, True),
    ("af.display", 0x41058894, 0x9400085F, 0x4105AA10, True),
    ("af.lit", 0x40F14E98, 0x94000471, 0x40F1605C, True),
    ("geom.plan.bl", 0x4105B368, 0x94000745, 0x4105D07C, True),
    ("geom.plan.tail", 0x4105AE3C, 0x14000890, 0x4105D07C, False),
    ("nraw.header.0", 0x40E7A10C, 0x94089144, 0x4109E61C, True),
    ("nraw.header.1", 0x40E7A174, 0x9408912A, 0x4109E61C, True),
    ("geom.replan", 0x40F681FC, 0x94001B86, 0x40F6F014, True),
    ("geom.sens_copy", 0x410AD7AC, 0x94163785, 0x4163B5C0, True),
    ("geom.dims.0", 0x4105B2C4, 0x9400001A, 0x4105B32C, True),
    ("geom.dims.1", 0x4105B3C4, 0x97FFFFDA, 0x4105B32C, True),
    ("geom.dims.2", 0x4105B44C, 0x97FFFFB8, 0x4105B32C, True),
    ("geom.dims.3", 0x4105B4D4, 0x97FFFF96, 0x4105B32C, True),
    ("geom.dims.4", 0x4105B55C, 0x97FFFF74, 0x4105B32C, True),
    ("geom.tail.d78c", 0x4105D78C, 0x1400016E, 0x4105DD44, False),
    ("geom.tail.d804", 0x4105D804, 0x1400021D, 0x4105E078, False),
    ("geom.tail.da18", 0x4105DA18, 0x140001DB, 0x4105E184, False),
    ("geom.eb40.0", 0x41054608, 0x9400294E, 0x4105EB40, True),
    ("geom.eb40.1", 0x41054854, 0x940028BB, 0x4105EB40, True),
    ("geom.eb40.2", 0x41055290, 0x9400262C, 0x4105EB40, True),
    ("geom.eb40.3", 0x41055520, 0x94002588, 0x4105EB40, True),
    ("geom.eb40.4", 0x410566F4, 0x94002113, 0x4105EB40, True),
    ("geom.ebc0.0", 0x41055304, 0x9400262F, 0x4105EBC0, True),
    ("geom.ebc0.1", 0x41055530, 0x940025A4, 0x4105EBC0, True),
    ("geom.ec38.0", 0x41054AB4, 0x94002861, 0x4105EC38, True),
    ("geom.ec38.1", 0x41054ADC, 0x94002857, 0x4105EC38, True),
    ("geom.ec38.2", 0x4105F00C, 0x97FFFF0B, 0x4105EC38, True),
    ("geom.ee00.0", 0x410557E4, 0x94002587, 0x4105EE00, True),
    ("geom.ee00.1", 0x41056F84, 0x94001F9F, 0x4105EE00, True),
    ("geom.ee00.2", 0x41057234, 0x94001EF3, 0x4105EE00, True),
    ("geom.ee00.3", 0x41057324, 0x94001EB7, 0x4105EE00, True),
    ("geom.ee00.4", 0x410574A0, 0x94001E58, 0x4105EE00, True),
    ("geom.ee00.5", 0x4105761C, 0x94001DF9, 0x4105EE00, True),
    ("geom.ee00.6", 0x410577B4, 0x94001D93, 0x4105EE00, True),
    ("geom.ee00.7", 0x4105794C, 0x94001D2D, 0x4105EE00, True),
    ("geom.ee00.8", 0x4105A4AC, 0x94001255, 0x4105EE00, True),
    ("geom.ee00t.0", 0x4105F288, 0x17FFFEDE, 0x4105EE00, False),
    ("geom.ee00t.1", 0x4105F344, 0x17FFFEAF, 0x4105EE00, False),
    ("geom.ee00t.2", 0x4105F3B8, 0x17FFFE92, 0x4105EE00, False),
    ("geom.cls.0", 0x41160364, 0x940056BE, 0x41175E5C, True),
    ("geom.cls.1", 0x41160738, 0x940055C9, 0x41175E5C, True),
    ("geom.cls.2", 0x411670F0, 0x94003B5B, 0x41175E5C, True),
    ("geom.cls.3", 0x4116BCA4, 0x9400286E, 0x41175E5C, True),
    ("geom.cls.4", 0x4116BD90, 0x94002833, 0x41175E5C, True),
    ("geom.cls.5", 0x4116BEA0, 0x940027EF, 0x41175E5C, True),
    ("geom.cls.6", 0x4116C31C, 0x940026D0, 0x41175E5C, True),
    ("geom.cls.7", 0x41175D68, 0x9400003D, 0x41175E5C, True),
    ("geom.cls.8", 0x411760D8, 0x97FFFF61, 0x41175E5C, True),
    ("geom.cls.9", 0x41176344, 0x97FFFEC6, 0x41175E5C, True),
    ("geom.cls.10", 0x41178418, 0x97FFF691, 0x41175E5C, True),
    ("geom.cls.11", 0x4117896C, 0x97FFF53C, 0x41175E5C, True),
    ("geom.cls.12", 0x41178B48, 0x97FFF4C5, 0x41175E5C, True),
    ("geom.cls.13", 0x41178D24, 0x97FFF44E, 0x41175E5C, True),
    ("geom.cls.14", 0x41179140, 0x97FFF347, 0x41175E5C, True),
    ("geom.cls.15", 0x41179368, 0x97FFF2BD, 0x41175E5C, True),
    ("geom.cls.16", 0x41179718, 0x97FFF1D1, 0x41175E5C, True),
    ("imenu.strip", 0x40480568, 0x94011630, 0x404C5E28, True),
    ("imenu.labels", 0x40480570, 0x97FFE39D, 0x404793E4, True),
    ("imenu.title0", 0x40486A04, 0x97FDFABE, 0x404054FC, True),
    ("imenu.title1", 0x40486A98, 0x97FDFA99, 0x404054FC, True),
    ("imenu.cur", 0x40505D08, 0x940000C2, 0x40506010, True),
    ("imenu.prev", 0x40505EB0, 0x97FFFB59, 0x40504C14, True),
    ("imenu.next", 0x40505EC4, 0x97FFFB71, 0x40504C88, True),
    ("imenu.apply", 0x40505F68, 0x97FBE761, 0x403FFCEC, True),
    ("imenu.match", 0x40505F70, 0x94000028, 0x40506010, True),
    ("prores.type", 0x40D22B7C, 0x97FFFD56, 0x40D220D4, True),
    ("prores.template", 0x40CEFD38, 0x97FFD7CA, 0x40CE5C60, True),
    ('movie.exfat_open', 0x40905b48, 0x2a1f03e3, None, False),
    ('movie.exfat_create', 0x40905de0, 0x52800023, None, False),
    ('movie.close', 0x402e6240, 0xf81e0ffe, None, False),
    ('movie.media_suspend', 0x402e4168, 0x94000287, 0x402e4b84, True),
    ('movie.thermal_sample', 0x4042892c, 0x97ffa694, 0x4041237c, True),
    ('thermal.event_call', 0x40f5c764, 0x94001c58, 0x40f638c4, True),
    ('gyro.evr_msg10_ok', 0x41025464, 0x14000009, 0x41025488, False),
)

SELECT_EVENTS = (0x2B3, 0x2B8, 0x2CC, 0x2DB)
TERMINAL_EVENT = 0x3F2
NRAW_FACTORS = (10, 20, 30, 40, 50, 60, 70, 15, 25)


def offset(address):
    if BASE <= address < BASE + 0x40000000:
        return address - BASE
    if DATA_VA <= address < DATA_VA + 0x3D9028:
        return address - DATA_VA + DATA_OFFSET
    raise ValueError(f"C2.01 address {address:#x} is outside the pinned image")


def branch_target(word, site):
    immediate = word & 0x03FFFFFF
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return (site + (immediate << 2)) & 0xFFFFFFFFFFFFFFFF


def validate(original):
    """Return the preimage rows or raise ValueError with the first mismatch."""
    digest = sha256(original).hexdigest()
    expected_sha = os.environ.get("FENESTRA_C201_IMAGE_SHA256", "").strip().lower()
    if expected_sha and digest != expected_sha:
        raise ValueError(f"C2.01 image SHA-256 differs: {digest}")
    rows = []
    for name, address, size, expected in WINDOWS:
        start = offset(address)
        actual = sha256(original[start:start + size]).hexdigest()
        if actual != expected:
            raise ValueError(f"{name} preimage differs at {address:#x}+{size:#x}")
        rows.append((name, address, size, bytes.fromhex(expected)))
    for name, site, expected, target, link in SITES:
        actual = struct.unpack_from("<I", original, offset(site))[0]
        if actual != expected:
            raise ValueError(f"{name} instruction differs at {site:#x}: {actual:#010x}")
        if target is not None:
            opcode = actual >> 26
            if opcode not in ((0x25,) if link else (0x05,)) or branch_target(actual, site) != target:
                raise ValueError(f"{name} branch differs at {site:#x}")
    video_desc = struct.unpack_from("<8Q", original, offset(0xA028CAE10))
    if video_desc[:4] != (0x80001003, 0x43CB3758, 0x43CB3868, 0x43CB4028):
        raise ValueError("video menu descriptor differs")
    if video_desc[4] & 0xFFFF != 45:
        raise ValueError("video menu row count differs")
    video_page = struct.unpack_from("<12Q", original, offset(0x452F5F10))
    if video_page[:11] != (0x10A0002, 0xA02902BB0, 0, 0, 0, 0xA028F55E0,
                           0, 0, 0, 0, 0xA028CAE10):
        raise ValueError("video page template differs")
    nraw_row = struct.unpack_from("<11I", original, offset(0x43CB3868 + 9 * 44))
    if nraw_row[6] != 0x31B5:
        raise ValueError("stock N-RAW row differs")
    iso_row = struct.unpack_from("<11I", original, offset(0x43CB3868 + 19 * 44))
    if iso_row[0] != 876 or iso_row[6] != 0x3006:
        raise ValueError("stock High ISO NR row differs")
    nraw_events = offset(0x43CDBCF8)
    terminal = [index for index in range(44)
                if struct.unpack_from("<Q", original, nraw_events + 32 * index)[0] == TERMINAL_EVENT]
    if terminal != [43]:
        raise ValueError("stock video row event table differs")
    iso_events = offset(0x43CDF438)
    iso_terminal = [index for index in range(45)
                    if struct.unpack_from("<Q", original, iso_events + 32 * index)[0] == TERMINAL_EVENT]
    if iso_terminal != [44]:
        raise ValueError("stock High ISO NR event table differs")
    monitor_desc = struct.unpack_from("<8Q", original, offset(0xA028C1F40))
    if monitor_desc[:4] != (0x80001200, 0x43B48558, 0x43B486F0, 0x43B497A0) or \
            monitor_desc[4] & 0xFFFF != 97:
        raise ValueError("monitor menu descriptor differs")
    monitor_page = struct.unpack_from("<12Q", original, offset(0x452F9270))
    if monitor_page[:11] != (0x1930002, 0xA02902BB0, 0, 0, 0, 0xA028F6CB0,
                             0, 0, 0, 0, 0xA028C1F40):
        raise ValueError("monitor page template differs")
    view_assist_row = struct.unpack_from("<11I",
                                         original, offset(0x43B486F0 + 88 * 44))
    if view_assist_row[0] != 1512 or view_assist_row[6] != 0x33D1:
        raise ValueError("stock View Assist row differs")
    monitor_events = offset(0x43B497A0)
    if struct.unpack_from("<Q", original, monitor_events + 88 * 8)[0] != 0x43B8CA08:
        raise ValueError("stock View Assist event pointer differs")
    va_events = offset(0x43B8CA08)
    va_terminal = [index for index in range(22)
                   if struct.unpack_from("<Q", original, va_events + 32 * index)[0] == TERMINAL_EVENT]
    if va_terminal != [21]:
        raise ValueError("stock View Assist event table differs")
    factors = struct.unpack_from("<9I", original, offset(0x45501514))
    if factors != NRAW_FACTORS:
        raise ValueError("stock N-RAW factor table differs")
    custom_page = struct.unpack_from("<12Q", original, offset(0xA0290C270))
    if custom_page[:2] != (0x01930002, 0xA02902BB0) or custom_page[5] != 0xA028F6CB0:
        raise ValueError("stock custom-settings page differs")
    custom_desc = struct.unpack_from("<8Q", original, offset(0xA028C1F40))
    if custom_desc[:5] != (0x80001200, 0x43B48558, 0x43B486F0, 0x43B497A0,
                           0x2C4003A004C0061) or (custom_desc[4] & 0xFFFF) != 97:
        raise ValueError("stock custom-settings descriptor differs")
    custom_rows = offset(0x43B486F0)
    if struct.unpack_from("<I", original, custom_rows + 29 * 44 + 24)[0] != 0x3487:
        raise ValueError("stock custom-settings row 29 differs")
    if struct.unpack_from("<I", original, custom_rows + 27 * 44 + 24)[0] != 0x32A6 or \
            struct.unpack_from("<I", original, custom_rows + 28 * 44 + 24)[0] != 0x32AB:
        raise ValueError("stock custom-settings Shooting/display group rows differ")
    group_rows = struct.unpack_from("<7I", original, offset(0x42BC0E94))
    group_first = struct.unpack_from("<7I", original, offset(0x42BC0E78))
    if group_rows[3] != 0x32A6 or group_first[3] != 0x32A5:
        raise ValueError("stock custom-settings group d boundary differs")
    custom_events = offset(0x43B497A0)
    if struct.unpack_from("<Q", original, custom_events + 29 * 8)[0] != 0x43B827E8:
        raise ValueError("stock custom-settings row 29 events differ")
    row29_events = offset(0x43B827E8)
    if struct.unpack_from("<I", original, row29_events + 22 * 32)[0] != 0x3F2:
        raise ValueError("stock custom-settings row 29 terminator differs")
    opened = [struct.unpack_from("<4Q", original, row29_events + 32 * index)
              for index in range(23) if struct.unpack_from("<Q", original, row29_events + 32 * index)[0] & 0xFFFF in SELECT_EVENTS]
    if len(opened) != 4 or any(entry[1:] != (0x403C2C5C, 0, 0x1BF) for entry in opened):
        raise ValueError("stock custom-settings row 29 select events differ")
    registry = offset(0xA0284AADE)
    if struct.unpack_from("<5H", original, registry + 51 * 10) != (0x3487, 0x3F55, 0x193, 0x1BF, 1):
        raise ValueError("stock custom-settings row 29 registry record differs")
    if (0x4033 & 0xFFF) != 51:
        raise ValueError("stock custom-settings row 29 registry code differs")
    type_rows = offset(0xA02BC9010) + 9 * 0x13
    mode_rows = [original[type_rows + mode] for mode in range(19)]
    if mode_rows[6:19] != list(range(0, 13)):
        raise ValueError("stock type-9 mode table differs")
    subject_page = struct.unpack_from("<12Q", original, offset(0xA02906210))
    if subject_page[:2] != (0x920002, 0xA02902BB0) or subject_page[5] != 0xA028F45A0 or \
            subject_page[10] != 0xA028DA590:
        raise ValueError("stock subject-detection page differs")
    subject_desc = struct.unpack_from("<8Q", original, offset(0xA028DA590))
    if subject_desc[:4] != (0x80001000, 0x43EC97A8, 0x43EC98B8, 0x43EC99F0) or \
            (subject_desc[4] & 0xFFFF) != 7:
        raise ValueError("stock subject-detection descriptor differs")
    subject_rows = offset(0x43EC98B8)
    subject_ids = [struct.unpack_from("<I", original, subject_rows + 44 * i + 24)[0]
                   for i in range(7)]
    if subject_ids != [0x2D7F, 0x2D80, 0x2D81, 0x2E75, 0x2D82, 0x2E76, 0x2D83]:
        raise ValueError("stock subject-detection row ids differ")
    if struct.unpack_from("<3Q", original, offset(0x43EC99F0)) != \
            (0x43F60820, 0x43F60A00, 0x43F60BE0):
        raise ValueError("stock subject-detection row events differ")
    area_page = struct.unpack_from("<12Q", original, offset(0xA029060F0))
    if area_page[:2] != (0x8F0002, 0xA02902BB0) or area_page[5] != 0xA028F4528 or \
            area_page[10] != 0xA028DA4A0:
        raise ValueError("stock AF-area page differs")
    area_desc = struct.unpack_from("<8Q", original, offset(0xA028DA4A0))
    if area_desc[:4] != (0x80001008, 0x43EC8EF8, 0x43EC9008, 0x43EC9218) or \
            (area_desc[4] & 0xFFFF) != 12:
        raise ValueError("stock AF-area descriptor differs")
    area_rows = offset(0x43EC9008)
    if struct.unpack_from("<11I", original, area_rows + 44)[0] != 0x2EC or \
            struct.unpack_from("<I", original, area_rows + 44 + 24)[0] != 0x2CD2 or \
            struct.unpack_from("<I", original, area_rows + 44 + 20)[0] != 0xBF7:
        raise ValueError("stock single-point AF row differs")
    if struct.unpack_from("<2I", original, offset(0x42BD9A60) + 8) != (0x2CD2, 1) or \
            struct.unpack_from("<2I", original, offset(0x42BD9A60) + 16) != (0x2D85, 0):
        raise ValueError("stock AF-area value map differs")
    if struct.unpack_from("<4I", original, offset(0x42BDB544)) != \
            (0x2D83, 0x2D7F, 0x2D80, 0x2D81):
        raise ValueError("stock subject-detection UI map differs")
    page_base = 0x452EFB50

    def photo_page(page, descriptor, rows, events, count, items, callbacks):
        page_va = page_base + page * 0x60
        desc_va = struct.unpack_from("<Q", original, offset(page_va + 0x50))[0]
        if desc_va != descriptor:
            raise ValueError(f"photo page {page} descriptor differs")
        desc = struct.unpack_from("<4Q", original, offset(desc_va))
        if desc[2] != rows or desc[3] != events:
            raise ValueError(f"photo page {page} table pointers differ")
        if struct.unpack_from("<H", original, offset(desc_va + 0x20))[0] != count:
            raise ValueError(f"photo page {page} row count differs")
        if tuple(struct.unpack_from("<I", original, offset(rows + 44 * i + 24))[0]
                 for i in range(count)) != items:
            raise ValueError(f"photo page {page} row item ids differ")
        cb = struct.unpack_from("<Q", original, offset(page_va + 0x28))[0]
        if cb != callbacks:
            raise ValueError(f"photo page {page} callbacks differ")

    photo_page(43, 0xA028D8560, 0x43EABDF0, 0x43EABE48, 2,
               (0x2A27, 0x2D89), 0xA028F3808)
    photo_page(44, 0xA028D85B0, 0x43EABFAC, 0x43EAC088, 5,
               (0x2C5B, 0x2A28, 0x2C59, 0x2C5A, 0x2CCF), 0xA028F3830)
    photo_page(45, 0xA028D8600, 0x43EAC28C, 0x43EAC2E8, 2,
               (0x2E18, 0x2E19), 0xA028F36F0)
    if struct.unpack_from("<I", original, offset(0x43EABDF0))[0] != 796:
        raise ValueError("photo image-area top row differs")
    if tuple(struct.unpack_from("<I", original, offset(0x43EAC28C + 44 * i))[0]
             for i in range(2)) != (1811, 1813):
        raise ValueError("photo tone-mode row labels differ")
    rows44 = 0x43EABFAC
    if tuple(struct.unpack_from("<I", original, offset(rows44 + 44 * i))[0]
             for i in (0, 1, 2, 3, 4)) != (1349, 801, 1096, 1350, 1416):
        raise ValueError("photo image-area choices differ")
    if struct.unpack_from("<Q", original, offset(0x43EABE48 + 8))[0] != 0x43F0A920:
        raise ValueError("photo alert handler table differs")
    if tuple(struct.unpack_from("<Q", original, offset(0x43EAC088 + 8 * i))[0]
             for i in range(5)) != (0x43F0AB20, 0x43F0AD60, 0x43F0AFA0, 0x43F0B1E0, 0x43F0B420):
        raise ValueError("photo area handler table differs")
    if struct.unpack_from("<Q", original, offset(0x43EAC2E8))[0] != 0x43F0B660:
        raise ValueError("photo SDR handler table differs")
    frame_page = struct.unpack_from("<12Q", original, offset(0xA02909450))
    if (frame_page[0] != 0x01180002 or frame_page[5] != 0xA028F5900 or
            frame_page[10] != 0xA028CB270):
        raise ValueError("frame-size page record differs")
    frame_desc = struct.unpack_from("<4Q", original, offset(0xA028CB270))
    if (frame_desc != (0x80001000, 0x43CB6138, 0x43CB628C, 0x43CB7860) or
            struct.unpack_from("<H", original, offset(0xA028CB270) + 0x20)[0] != 127):
        raise ValueError("frame-size descriptor differs")
    frame_ids = (
        0x3190, 0x3191, 0x3192, 0x3193, 0x3194,
        0x3197, 0x3198, 0x3199, 0x319A, 0x319B,
        0x3201, 0x3202, 0x3203, 0x3204, 0x3205,
        0x3206, 0x3207, 0x3208, 0x3209, 0x320A,
    )
    frame_indices = (68, 69, 70, 71, 72, 80, 81, 82, 83, 84, 73, 74, 75, 76, 77, 85, 86, 87, 88, 89)
    for index, row_id in zip(frame_indices, frame_ids):
        actual = struct.unpack_from("<I", original, offset(0x43CB628C) + 44 * index + 24)[0]
        if actual != row_id:
            raise ValueError(f"frame-size row {index} id differs")
    for index, row_id, rate, size in (
            (68, 0x3190, 4, 6), (69, 0x3191, 5, 6), (70, 0x3192, 6, 6),
            (80, 0x3197, 4, 4), (81, 0x3198, 5, 4), (82, 0x3199, 6, 4)):
        mode = struct.unpack_from("<6I", original, offset(0x42BD02DC) + 24 * index)
        if mode[:4] != (row_id, 6, rate, size):
            raise ValueError(f"frame-size mode row {index} differs")
    if struct.unpack_from("<Q", original, offset(0xA02993530))[0] != 0x40707038:
        raise ValueError("ProRes NCTG stock pointer differs")
    return rows


def in_stage6_mapped(address, size):
    """Return True iff [address, address+size) lies inside stage-6 mapped EG or DDR."""
    if size <= 0:
        return False
    end = address + size
    return ((STAGE6_SAFE_BEGIN <= address and end <= STAGE6_SAFE_END) or
            (STAGE6_DDR_BEGIN <= address and end <= STAGE6_DDR_END))


def in_safe_rodata(address, size):
    """Return True iff [address, address+size) lies strictly inside 0x41800000-0x451f8fff."""
    return size > 0 and STAGE6_SAFE_BEGIN <= address and (address + size) <= STAGE6_SAFE_END


def is_runtime_mutated_ddr(address, size):
    """Return True if a host-verified 0xA0... DDR window is mutated before stage 6."""
    return (address, size) in RUNTIME_MUTATED_DDR_WINDOWS


def window_flags(address, size):
    """Tag unmapped or runtime-mutated stage-6 windows as host-verified & deferred."""
    if in_stage6_mapped(address, size) and not is_runtime_mutated_ddr(address, size):
        return 0
    return FX_Z63_PREIMAGE_DEFERRED | FX_Z63_PREIMAGE_HOST_VERIFIED


def audit_ranges():
    """Classify all WINDOWS and SITES relative to stage-6 mapped & 0x41800000-0x451f8fff bounds."""
    outside_rodata = []
    deferred_windows = []
    for name, address, size, _expected in WINDOWS:
        if not in_safe_rodata(address, size):
            zone = ("eg_code" if BASE <= address and address + size <= STAGE6_SAFE_BEGIN else
                    "ddr" if STAGE6_DDR_BEGIN <= address and address + size <= STAGE6_DDR_END else
                    "outside_unmapped")
            outside_rodata.append({
                "name": name, "address": f"{address:#x}", "bytes": size,
                "zone": zone, "flags": window_flags(address, size),
            })
        if window_flags(address, size) != 0:
            deferred_windows.append({
                "name": name, "address": f"{address:#x}", "bytes": size,
                "flags": window_flags(address, size),
            })
    outside_sites = [
        {"name": name, "site": f"{site:#x}",
         "zone": "eg_code" if BASE <= site < STAGE6_SAFE_BEGIN else "other"}
        for name, site, _exp, _tgt, _lnk in SITES
        if not (STAGE6_SAFE_BEGIN <= site < STAGE6_SAFE_END)
    ]
    return {
        "safe_rodata_range": [f"{STAGE6_SAFE_BEGIN:#x}", f"{STAGE6_SAFE_END - 1:#x}"],
        "stage6_mapped_code_range": [f"{BASE:#x}", f"{STAGE6_SAFE_BEGIN - 1:#x}"],
        "stage6_mapped_ddr_range": [f"{STAGE6_DDR_BEGIN:#x}", f"{STAGE6_DDR_END - 1:#x}"],
        "windows_outside_safe_rodata": outside_rodata,
        "windows_deferred": deferred_windows,
        "sites_outside_safe_rodata": outside_sites,
    }


def assembly_rows(rows):
    lines = [".p2align 3", ".global fx_z63_item51_preimages", "fx_z63_item51_preimages:"]
    for _name, address, size, expected in rows:
        flags = window_flags(address, size)
        lines.append(f".quad {address:#x}")
        lines.append(f".word {size:#x},{flags:#x}")
        lines.append(".byte " + ",".join(str(byte) for byte in expected))
    lines.extend((".quad 0", ".word 0,0", ".byte " + ",".join("0" for _ in range(32))))
    return lines
