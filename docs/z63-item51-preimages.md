# Item 51 C2.01 preimage table

Pinned unmodified EG:
`<stock-image-sha256>`
(88,830,365 bytes).

`host/z63_item51_preimages.py` validates all combined Item 51, N-Log/VA, C5 AF, and photo tools windows and instruction
sites (exact word and branch target). `tests/verify_item51_preimages.py`
re-disassembles the sites against the same image.

下表保留首批条目，完整清单以
`host/z63_item51_preimages.py` 为准。

| Window | VA | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| menu.page | `0x403edb18` | 52 | `00bc14103c5f91003185846a0eaaafa473b32de86fe2948b4707f8b833532204` |
| menu.text | `0x40339f30` | 108 | `366c1a304e32e745c6f2641d084d2c334960f26e895eb9b35d98a02f863af2ce` |
| menu.navigate | `0x403c0464` | 16 | `f6cefc70ffdb159bac2c5e629dd86637f8fb701a59dc51f827ffd429a3ba3d31` |
| menu.open | `0x403be714` | 52 | `bf5739f4faf25b2cd21e101da8c079fc9b2426cf9b376dbcb7b899260c043723` |
| video.template (outside stage-6 safe range, flags=0x3) | `0x452f5f10` | 96 | `4b67ab248b7438eeee42a4cd8f364217bba1b519db7342c58b5d3baa76b6465b` |
| monitor.template (outside stage-6 safe range, flags=0x3) | `0x452f9270` | 96 | `f19c9279159817593011343589ed9ccda6a3be824e11fdda84ad4a81119ef493` |
| video.descriptor | `0xa028cae10` | 64 | `d2afbf4ffe2c063348f1de6e6345d007d33784c16535129372c546988a56656e` |
| video.header | `0x43cb3758` | 272 | `cea1c2b5ae7e7695430e5ff03ab9c912b653489c7812f25c3ccb55ffeb3338a7` |
| video.rows | `0x43cb3868` | 1980 | `16650ac7b983da0252b8039034131246899d0f7f72aad2bd25f2839e3629e195` |
| video.events | `0x43cb4028` | 360 | `a3fbc78a4801874178ae2838bbc085ce15a81711c0a03f83a8b0c874ffb872cb` |
| video.high_iso_events | `0x43cdf438` | 1440 | `d998495b59670ef306ec65868783c70f1dcd3d780b23d8834f345089a197024e` |
| video.nraw_events | `0x43cdbcf8` | 1408 | `34f31e7f2167d1bf36e3f6ed1c6462ecd08f7ee4e4b93523889872969d91350f` |
| monitor.descriptor | `0xa028c1f40` | 64 | `2b73cf684323067f199bf23709af53919cef84c823920e6f52e15ba00a4286ec` |
| monitor.header | `0x43b48558` | 272 | `738287a950dbd9ece76e9751f70c6aae563fd4aebad371ca9a66d1f53f26e40b` |
| monitor.rows | `0x43b486f0` | 4268 | `bafa73f71b8248839a51e4f858294d5cc5538c13424c0cc2cb141c93c39af003` |
| monitor.events | `0x43b497a0` | 776 | `a9ac8c1a639f7d2bcf2e4b8478c77e29ecb67347eb5e627705b395e3c2cb4a54` |
| monitor.view_assist_events | `0x43b8ca08` | 704 | `961196be983a834ab7a45993aaa5b52edb45d62bc7596e15eb4db7aeb2b214aa` |
| setup.descriptor | `0xa028d5590` | 64 | `e9b580d506d734383f96076c9e3327f2ae80e352d72022d417a937e14e3c4ed8` |
| setup.header | `0x43e2a5e0` | 272 | `99087ceca3f1a9953089a5e3d3fbef336891995880499b1678f1b60bc7352786` |
| setup.rows | `0x43e2a6f0` | 2200 | `af932d33669a7ee214cb269d24d02ba23339a5abceb542a1ed7c626fccd6f1fc` |
| setup.events | `0x43e2af88` | 400 | `3b2580a7edd0d9ac093221b8c2da053a28ac5398c5ac5fc056febde539a265e7` |
| setup.navigation | `0x43e5c558` | 1792 | `7fd517712d2fe3694cacb95e210dcf9e5d58a95e18ddcfdd042caf20629828b0` |
| nraw.callers | `0x40e67880` | 496 | `910eaca852d9a3333735ba18090101abc4ef643ca28604463001dbb65d5b8828` |
| nraw.budget | `0x40e67d0c` | 736 | `575d82233eed885b9770ad8c7b6d74a794b74cf78ba05a3bdc56b2a702fb93f3` |
| nraw.factor (deferred: outside `0x41800000-0x451f8fff`) | `0x45501514` | 36 | `e7ffc24dceb03a023f83023118c287d551b7aa0cb8d986b15d1c72201eec2f6d` |
| log.type.tone_site | `0x410a248c` | 16 | `df8a9321361272a7ab8c9cd06ea834235d43b79904c3de7c002920ec1b877977` |
| log.type.map_entry | `0x410a47a0` | 16 | `1555c919ca17b1d76c204bf6093ff43293805eeca1aa8ad3727b53d2ea384478` |
| log.type.tpl_site | `0x410a1be4` | 24 | `00c52162f1ac136fda8f61e11031d2e7a5eab9aa5cbcaf0f1c555f195fd9a169` |
| log.type.e4084 | `0x410a4084` | 16 | `57d49fffa53ffa0e6a26aabcc84506ae2dbe0c0df7125628ebefe4fc4106b837` |
| log.type.e2be8 | `0x410a2be8` | 16 | `8eda154c7945090ee5841630b346a9efb3d15f9072b6614b92ffaa83e7bd5178` |
| log.type.curve_entry | `0x41127250` | 16 | `a69542fc1caa940b63437555657982b6e9c9fd2d8cb7e3670a71805b7f3f056f` |
| log.type.colr_len | `0x40ce95bc` | 32 | `dea11994b2636538160d4d3782f4854f98ad077a041f37396fd8d59d11e3f107` |
| log.type.colr_pay | `0x40ce9238` | 16 | `3646108c1925983b062b0d76b0bb831ec3a4e9111ef377c669fda551248d5213` |
| log.type.pc_id | `0xa029988f4` | 8 | `d768eb9b1039801cebfbe3731320cef6be84069892cac5161aa65952fc6b5dab` |
| log.type.nlog_template | `0x441d4464` | 272 | `0e5b6060975f9190eb0283935f66a799c0db7213e991c1d858cc12fc01acb82e` |
| log.type.hlg_template | `0x441d4574` | 272 | `6610a2af6e9813d7e29758966d9c609747342963f2f60b89f9120e7d49d889eb` |
| log.type.cave_log3g10 | `0x416f1000` | 2048 | `e5a00aa9991ac8a5ee3109844d84a55583bd20572ad3ffcd42792f3c36b183ad` |
| log.type.cave_slog3 | `0x416f1800` | 2048 | `e5a00aa9991ac8a5ee3109844d84a55583bd20572ad3ffcd42792f3c36b183ad` |
| viewassist.matrix_site | `0x402d8ee4` | 16 | `021edf9958ad9927f278a0a6b777f7c5c3d02d046232e46745055996f12ea3b5` |
| viewassist.curve_site | `0x402d9078` | 16 | `4a9c5bef21e10616286d2d173b0b43dd48b2be5f05ed3468be0fedcd9110f7f3` |
| viewassist.key_consumer_a | `0x406651dc` | 96 | `0c8f5e6294b8201a593030ef01b8d56f92e0ff580bfa5418378340091a4b57a0` |
| viewassist.key_consumer_b | `0x40665e58` | 80 | `282543ebbb6d1df1cbc972794cdb3ef1b1c214d3778b61beb2bfbd68500af3f5` |
| viewassist.key_consumer_c | `0x40671004` | 80 | `db5cef01e51d1917b4341d9061f506ba389850f27edef82282d34c07e642f8da` |
| viewassist.stock_m0 | `0xa02810cb8` | 48 | `db4739794759df49cd654eddfdfd8f463e07571db423728b11724b2991e6d59a` |
| viewassist.stock_b0 | `0xa02811e48` | 256 | `ed0cfd98a6ff0ee5db6efece90183abd82a3bcf4c460ab7665f27b4367afcff7` |
| viewassist.stock_pointers | `0x41876b70` | 384 | `1953d190b90e39fcfb483bd90f6e6ca84520af48e714f8aba42fcfbece9cbc7f` |
| af.subject.page | `0xa02906210` | 96 | `cd3af16ab9bf951104f998155d4728354d52398f2e8e01582968119fb8e76a81` |
| af.subject.descriptor | `0xa028da590` | 64 | `0dcd94ac6897fabc81d4c8b549a952273f2220ffa64156272e788270e6056b7d` |
| af.subject.header | `0x43ec97a8` | 272 | `8678080998640d225ec74c50c2d80add0d68f1872ac4c88c1f8c707a9ebe46f7` |
| af.subject.rows | `0x43ec98b8` | 308 | `20db6918b419c8723358e230c589f34e17d1b7494a4beec993ee51dc6ceabcfc` |
| af.subject.events | `0x43ec99f0` | 56 | `2f3f6822a684616205302545a4a150e2459807287784c4c5454ead4854f64659` |
| af.subject.row0_events | `0x43f60820` | 480 | `02e7efbf9e4c514cb5bc32722338d4a0a50b301fda43a9b258b8266ef5d21ab1` |
| af.subject.callbacks | `0xa028f45a0` | 48 | `0a4c781bd451c86539033028a325c3b6d9a567b6038649ccc935645960ff5a88` |
| af.subject.get | `0x4061dbb4` | 108 | `950e09b67a77369accce2afd147fe43b8f3394c9322984f8981082295dd76c63` |
| af.subject.set | `0x4061dc30` | 112 | `7f91e829b06424985f0f8d4f39d40e461f0043512711d9fff04ed246e6053c6e` |
| af.subject.map_ids | `0x42bdb544` | 28 | `92f267e3829c8f145fc4be59c5994978693e89ed0b46270fe7ad62f2b7ac34d1` |
| af.subject.map_pairs | `0x42bd9ab8` | 56 | `b178db8752a0dfcddc933539db42652433bc17f51f1d88ec77c4a0d3923dfae9` |
| af.area.page | `0xa029060f0` | 96 | `954967584e3764021c49657864f5f9dbbd8e2f53ffa90bf08f659b87f08cf97d` |
| af.area.descriptor | `0xa028da4a0` | 64 | `0c10baf1456cb4af949e78e81127087672e4cbd97887b23caacb94f05b80ecaf` |
| af.area.header | `0x43ec8ef8` | 272 | `9fb19f9497d02c1182c5086e2aaffd00f417c62515ed8281527bdad61a46473d` |
| af.area.rows | `0x43ec9008` | 528 | `80ac8b806f69314c79eb10b0e1b5adf4856881610bfe88fd3e909aa59efeba83` |
| af.area.events | `0x43ec9218` | 96 | `0c549dff1e3a2b3bd643d13ce2e45be8f70717372902752eecd9d1d78fa71abe` |
| af.area.callbacks | `0xa028f4528` | 48 | `7e26cbc5630111dc1937c4587320625b07b6793eef4c07f15afb1afca45121ae` |
| af.area.get | `0x4061d214` | 380 | `c623e92d1c08efa5f00a5582815f0cfed85c7ceae1972dd0b6f751bfd4b0f550` |
| af.area.commit | `0x4061d3b8` | 192 | `4d1550a0464edf34de6193277abcc8bcca21d97e797e607d4f17cf3c1792f6a9` |
| af.area.map_values | `0x42bd9a60` | 88 | `e8728b2d608c0be4d421d062f7f2a58f83970f70cd7c46d0a45c0c66346e99e4` |
| af.area.jump_table | `0x42bd7d7b` | 14 | `582cf064d7108c32f92948989438d0dad1961dd8c28717768120d103aac46525` |
| af.gate.photo | `0x4047c9dc` | 160 | `aefd0241525c8f59092f7a235739db2ee8da2ea21b068ca922f511c99b761319` |
| af.gate.video | `0x404b0a14` | 160 | `2fd4d9f73f64bf34200b44ff62613d415fc27df50ab610cddaff610ffba1161a` |
| af.gate.context | `0x40509bdc` | 1440 | `dbf895019bc9ddcf31d938a1991fa6842bd92a40ef03cc6ce1ec8d29e54dec73` |
| af.gate.setting_get | `0x403ffcd0` | 4 | `46ddad87c3894407756c6f2563431fa6563d5a8dad4e12ec7dce2b0c04c308a8` |
| af.gate.focus_helpers | `0x403b42b8` | 96 | `610c7c292dba419397b4853633c69033db3764d6a4fbf7c0b14499deecb699f4` |
| af.gate.subject_off | `0x403b6a34` | 32 | `bf78f995de7960f0f7e6e8d48e63c9a83bd4aa5bd593f91c5960d646d0080e4f` |
| photo.page43 (deferred: outside stage-6 mapping) | `0x452f0b70` | 96 | `1fc9d39dcca115ff50f31f5fcb695bd4adbc8f093d34f669c0a6f1c288dedc35` |
| photo.page44 (deferred: outside stage-6 mapping) | `0x452f0bd0` | 96 | `2c11831dfa7168a5a382309bf079433963cb9ada709098d9db84b3f910b54a3b` |
| photo.page45 (deferred: outside stage-6 mapping) | `0x452f0c30` | 96 | `2a6e6ff4ff486fe8c67974c2051e6015ada884317ad94f855c68f2915419b609` |
| photo.desc43 | `0xa028d8560` | 64 | `8e7353de64758e47f00f384b294318b146417ff7fcaa10f84e025b2fe69b16e0` |
| photo.desc44 | `0xa028d85b0` | 64 | `cad4d53df66a61e20cb5a4a99597deb97a866651d5276160d669d65aa964cbfb` |
| photo.desc45 | `0xa028d8600` | 64 | `4e9e7af0a583a2d423a7368a1529c97feac052b61e6fdcb7e7122381157184bb` |
| photo.cb43 | `0xa028f3808` | 40 | `994ecbd90f0488c5fff80d2770d62b5ce6bb542774c8f6a1f7a8bfd25aad823f` |
| photo.cb44 | `0xa028f3830` | 40 | `ad36584cf169ec47f87a9144a9ac59157bc659be85030eeb7edbcf0c9523d84e` |
| photo.cb45 | `0xa028f36f0` | 40 | `f37c439b1e5898177cdce9ccc12b941e8d5abbbd963da30a25c6e1c1829757a3` |
| photo.rows43 | `0x43eabdf0` | 88 | `2f2eacb3008f0fda573ddace57aef845d6dc07d06f26c67ab2b58e0f1df62487` |
| photo.events43 | `0x43eabe48` | 16 | `344cc5c50c2a0eabd61b4ec5e7e3d1c7b84864b7b193eb45bb91ebd41719a7c2` |
| photo.handlers43.alert | `0x43f0a920` | 576 | `0c506468a6c5ba562258ad9613752c45437a668eaa48f10863aa7ed25826ceaf` |
| photo.rows44 | `0x43eabfac` | 220 | `e93626c4fdc75dcc154c6a50776c7bc254f6318a84a59355e5c1312b8de96f5d` |
| photo.events44 | `0x43eac088` | 40 | `635d7faa4b8d4bc3eb7d07282de5e75aaccb823ddfcceaeaea4e0670f117f03d` |
| photo.handlers44.all | `0x43f0ab20` | 2880 | `b259f1115b21998b7906bc284246369a38d01514c63dcae241e9264d665c8633` |
| photo.rows45 | `0x43eac28c` | 88 | `dccbe5e99d5855c63f767312cd6734e011bd4ffa4590789fa5867b71d74f03b0` |
| photo.events45 | `0x43eac2e8` | 16 | `9cc3707dd1a36d2167576b91d884e2c2939cd682687f0eb2826198498414e794` |
| photo.handlers45.sdr | `0x43f0b660` | 576 | `f048d543bad0198f48fd4ff171d95fa11804bdd2a0e065257e3323c2790aba98` |
| photo.setting_get | `0x403ffcd0` | 16 | `935eaeffe661b037a4c6c6773b73176ad1ec8c128c1839df5cc3511b94250f7a` |
| photo.setting_set | `0x403ffcd4` | 16 | `3ba471075950703ee1d8bfc060ae047b0af5b4e1bff09d9ef7fe437c5a5c7a9b` |
| photo.setting_leaf_get | `0x410df0bc` | 64 | `6992664e6312352623f9a88d35b3502d0b21c594a193d108f47d8d1def8e2041` |
| photo.setting_leaf_set | `0x410df3d0` | 64 | `076cf6228fab5eff112da27f4bd6deba9b9bb442b17ecbdb3d2ffc960bbb352e` |
| photo.ui_find | `0x403c07b8` | 64 | `d57e348bbd3817d1d97bf46fb250d00fc14782cae5705dc2a8c00b9d49ff6fc3` |
| photo.ui_select | `0x403c2f78` | 96 | `9ef09dcdcc597af391dacd60262b71d037fa3ec2d98a032d53043e55eb10bfe7` |
| photo.ui_state | `0x403bf168` | 16 | `c153694ae4309aa81d65f35654d6b6b100b4d9d93573b9db81e982ec5313fb7e` |
| photo.ui_item | `0x403c0f8c` | 80 | `ec2a26c04bdc4d427bb5838f55ac5c0f6be973c78cfc45fe8e38dc047b24f0d9` |
| photo.ui_focus | `0x403c0ffc` | 80 | `57dbfc1491b01ffedcac350b2f8464d9996998ab76a625a1382b8a97ae69325f` |
| photo.ui_back | `0x403c32c8` | 96 | `e206a55d12d2aedf1a1a95d08d7c9849207bff4fd02cccd4254616550b285a60` |
| photo.ui_enter | `0x406087a0` | 144 | `7b0f3e7ddf39a98673285715578fbb94859efc001eea22a83ad02d37e8fb38cb` |

ProRes 422 (`prores.*`) windows and sites are pinned in `host/z63_item51_preimages.py`.
