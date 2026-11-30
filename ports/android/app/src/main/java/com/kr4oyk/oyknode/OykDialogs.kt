// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 KR4OYK - David Kuder

package com.kr4oyk.oyknode

import android.content.res.Configuration
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import java.io.File

@Composable
fun AddIfaceWizardCard(
    existingIfaces: List<InterfaceConfigState>,
    initialStep: Int = 1,
    onDismiss: () -> Unit,
    onCommit: (InterfaceConfigState) -> Unit
) {
    val drivers = listOf("axudp", "axip", "ppp", "kiss-serial", "kiss-tcp", "telnet")
    var step by remember { mutableIntStateOf(initialStep.coerceIn(1, 4)) }
    var selectedType by remember { mutableStateOf("axudp") }
    var id by remember { mutableStateOf(deriveDefaultIfaceId(existingIfaces, "axudp")) }
    var description by remember { mutableStateOf("New AXUDP Interface") }
    var host by remember { mutableStateOf("0.0.0.0") }
    var port by remember { mutableStateOf("10094") }
    var netmask by remember { mutableStateOf("255.255.255.0") }
    var device by remember { mutableStateOf("usb0") }
    var allowInbound by remember { mutableStateOf(true) }
    var allowOutbound by remember { mutableStateOf(true) }
    var allowSameIface by remember { mutableStateOf(true) }
    var learnedPolicy by remember { mutableStateOf("reject") }
    var flowControl by remember { mutableStateOf("hardware") }

    Surface(
        shape = RoundedCornerShape(16.dp),
        tonalElevation = 6.dp,
        modifier = Modifier.fillMaxWidth()
    ) {
        Column(modifier = Modifier.padding(18.dp)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("Add Interface", style = MaterialTheme.typography.titleLarge)
                Surface(
                    color = MaterialTheme.colorScheme.primaryContainer,
                    shape = RoundedCornerShape(8.dp)
                ) {
                    Text(
                        "Step $step/4",
                        style = MaterialTheme.typography.labelMedium,
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 4.dp)
                    )
                }
            }
            Spacer(Modifier.height(6.dp))
            LinearProgressIndicator(
                progress = { step / 4f },
                modifier = Modifier.fillMaxWidth()
            )
            Spacer(Modifier.height(12.dp))

            when (step) {
                1 -> {
                    Text("Choose driver protocol:", style = MaterialTheme.typography.titleSmall)
                    Spacer(Modifier.height(8.dp))
                    drivers.forEach { drv ->
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clickable {
                                    selectedType = drv
                                    id = deriveDefaultIfaceId(existingIfaces, drv)
                                    allowOutbound = drv != "telnet"
                                    description = "New ${drv.uppercase()} Interface"
                                }
                                .padding(vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            RadioButton(
                                selected = selectedType == drv,
                                onClick = {
                                    selectedType = drv
                                    id = deriveDefaultIfaceId(existingIfaces, drv)
                                    allowOutbound = drv != "telnet"
                                    description = "New ${drv.uppercase()} Interface"
                                }
                            )
                            Text(drv, style = MaterialTheme.typography.bodyMedium)
                        }
                    }
                }
                2 -> {
                    Text("Identity & Transport Endpoint", style = MaterialTheme.typography.titleSmall)
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = id,
                        onValueChange = { id = it },
                        label = { Text("Interface ID") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth()
                    )
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = description,
                        onValueChange = { description = it },
                        label = { Text("Description") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth()
                    )
                    Spacer(Modifier.height(8.dp))
                    if (selectedType == "kiss-serial" || selectedType == "ppp") {
                        OutlinedTextField(
                            value = device,
                            onValueChange = { device = it },
                            label = { Text("Serial / USB Device") },
                            singleLine = true,
                            modifier = Modifier.fillMaxWidth()
                        )
                        Spacer(Modifier.height(8.dp))
                    }
                    OutlinedTextField(
                        value = host,
                        onValueChange = { host = it },
                        label = { Text("Bind Host / Peer Host") },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth()
                    )
                    if (selectedType == "axudp" || selectedType == "axip") {
                        Spacer(Modifier.height(8.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            OutlinedTextField(
                                value = port,
                                onValueChange = { port = it },
                                label = { Text("Port") },
                                singleLine = true,
                                modifier = Modifier.weight(1f)
                            )
                            OutlinedTextField(
                                value = netmask,
                                onValueChange = { netmask = it },
                                label = { Text("Netmask") },
                                singleLine = true,
                                modifier = Modifier.weight(1.4f)
                            )
                        }
                    }
                }
                3 -> {
                    Text("Direction, Digipeating & Learned Policy", style = MaterialTheme.typography.titleSmall)
                    Spacer(Modifier.height(8.dp))
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(checked = allowInbound, onCheckedChange = { allowInbound = it })
                        Text("Allow Inbound Connections")
                    }
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(
                            checked = allowOutbound && selectedType != "telnet",
                            enabled = selectedType != "telnet",
                            onCheckedChange = { allowOutbound = it }
                        )
                        Text(if (selectedType == "telnet") "Allow Outbound (Disabled for Telnet)" else "Allow Outbound Connections")
                    }
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(checked = allowSameIface, onCheckedChange = { allowSameIface = it })
                        Text("Allow Outbound on Same Interface")
                    }
                    Spacer(Modifier.height(8.dp))
                    if (selectedType == "kiss-serial" || selectedType == "ppp") {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text("Flow Control", style = MaterialTheme.typography.labelLarge)
                            OutlinedButton(onClick = {
                                flowControl = when (flowControl) {
                                    "hardware" -> "xonxoff"
                                    "xonxoff" -> "none"
                                    else -> "hardware"
                                }
                            }) {
                                Text(flowControl.uppercase())
                            }
                        }
                        Spacer(Modifier.height(8.dp))
                    }
                    Text("Learned Peer Policy: $learnedPolicy", style = MaterialTheme.typography.labelLarge)
                }
                else -> {
                    Text("Review Interface Summary", style = MaterialTheme.typography.titleSmall)
                    Spacer(Modifier.height(8.dp))
                    Card(modifier = Modifier.fillMaxWidth()) {
                        Column(modifier = Modifier.padding(12.dp)) {
                            Text("ID: $id ($selectedType)", fontWeight = FontWeight.Bold)
                            Text("Endpoint: $host:$port")
                            Text("Netmask: $netmask")
                            Text("Inbound: $allowInbound | Outbound: $allowOutbound")
                            Text("Same-Iface: $allowSameIface | Learned: $learnedPolicy")
                        }
                    }
                }
            }

            Spacer(Modifier.height(14.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                TextButton(onClick = onDismiss) { Text("Cancel") }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (step > 1) {
                        OutlinedButton(onClick = { step -= 1 }) { Text("Back") }
                    }
                    Button(onClick = {
                        if (step < 4) {
                            step += 1
                        } else {
                            onCommit(
                                InterfaceConfigState(
                                    id = id.ifBlank { "axudp1" },
                                    type = selectedType,
                                    description = description,
                                    host = host,
                                    port = port.toIntOrNull() ?: 10093,
                                    netmask = netmask,
                                    device = device,
                                    flowControl = flowControl,
                                    allowInbound = allowInbound,
                                    allowOutbound = allowOutbound && selectedType != "telnet",
                                    allowSameInterface = allowSameIface,
                                    learnedPeerPolicy = learnedPolicy,
                                    status = "UP"
                                )
                            )
                        }
                    }) {
                        Text(if (step < 4) "Next" else "Create")
                    }
                }
            }
        }
    }
}

@Composable
fun AddIfaceWizardDialog(
    existingIfaces: List<InterfaceConfigState>,
    initialStep: Int = 1,
    onDismiss: () -> Unit,
    onCommit: (InterfaceConfigState) -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        AddIfaceWizardCard(existingIfaces, initialStep, onDismiss, onCommit)
    }
}

fun deriveDefaultIfaceId(existing: List<InterfaceConfigState>, type: String): String {
    val prefix = when (type) {
        "kiss-serial", "kiss-tcp" -> "kiss"
        else -> type
    }
    for (idx in 0 until 64) {
        val cand = "$prefix$idx"
        if (existing.none { it.id.equals(cand, true) }) return cand
    }
    return "${prefix}0"
}

@Composable
fun EditIfaceCard(
    initial: InterfaceConfigState,
    onDismiss: () -> Unit,
    onSave: (InterfaceConfigState) -> Unit
) {
    var description by remember { mutableStateOf(initial.description) }
    var host by remember { mutableStateOf(initial.host) }
    var port by remember { mutableStateOf(initial.port.toString()) }
    var netmask by remember { mutableStateOf(initial.netmask) }
    var allowInbound by remember { mutableStateOf(initial.allowInbound) }
    var allowOutbound by remember { mutableStateOf(initial.allowOutbound) }
    var allowSameIface by remember { mutableStateOf(initial.allowSameInterface) }
    var learnedPolicy by remember { mutableStateOf(initial.learnedPeerPolicy) }
    var flowControl by remember { mutableStateOf(initial.flowControl) }

    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(
            modifier = Modifier
                .padding(18.dp)
                .verticalScroll(rememberScrollState())
        ) {
            Text("Edit Interface: ${initial.id} (${initial.type})", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(10.dp))
            OutlinedTextField(value = description, onValueChange = { description = it }, label = { Text("Description") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(8.dp))
            OutlinedTextField(value = host, onValueChange = { host = it }, label = { Text("Bind Host") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(value = port, onValueChange = { port = it }, label = { Text("Bind Port") }, modifier = Modifier.weight(1f))
                OutlinedTextField(value = netmask, onValueChange = { netmask = it }, label = { Text("Netmask") }, modifier = Modifier.weight(1.3f))
            }
            Spacer(Modifier.height(8.dp))
            Row(verticalAlignment = Alignment.CenterVertically) {
                Checkbox(checked = allowInbound, onCheckedChange = { allowInbound = it })
                Text("Allow Inbound")
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Checkbox(
                    checked = allowOutbound && initial.type != "telnet",
                    enabled = initial.type != "telnet",
                    onCheckedChange = { allowOutbound = it }
                )
                Text("Allow Outbound")
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Checkbox(checked = allowSameIface, onCheckedChange = { allowSameIface = it })
                Text("Allow Same Interface")
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("Learned Peer Policy", style = MaterialTheme.typography.bodyMedium)
                OutlinedButton(onClick = {
                    learnedPolicy = when (learnedPolicy) {
                        "reject" -> "inbound"
                        "inbound" -> "allow"
                        else -> "reject"
                    }
                }) {
                    Text(learnedPolicy.uppercase())
                }
            }
            if (initial.type == "kiss-serial" || initial.type == "ppp") {
                Spacer(Modifier.height(8.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text("Flow Control", style = MaterialTheme.typography.bodyMedium)
                    OutlinedButton(onClick = {
                        flowControl = when (flowControl) {
                            "hardware" -> "xonxoff"
                            "xonxoff" -> "none"
                            else -> "hardware"
                        }
                    }) {
                        Text(flowControl.uppercase())
                    }
                }
            }
            Spacer(Modifier.height(12.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                TextButton(onClick = onDismiss) { Text("Cancel") }
                Spacer(Modifier.width(8.dp))
                Button(onClick = {
                    onSave(
                        initial.copy(
                            description = description,
                            host = host,
                            port = port.toIntOrNull() ?: initial.port,
                            netmask = netmask,
                            allowInbound = allowInbound,
                            allowOutbound = allowOutbound && initial.type != "telnet",
                            allowSameInterface = allowSameIface,
                            learnedPeerPolicy = learnedPolicy,
                            flowControl = flowControl
                        )
                    )
                }) { Text("Save Interface") }
            }
        }
    }
}

@Composable
fun EditIfaceDialog(
    initial: InterfaceConfigState,
    onDismiss: () -> Unit,
    onSave: (InterfaceConfigState) -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        EditIfaceCard(initial, onDismiss, onSave)
    }
}

@Composable
fun EditPeerCard(
    initial: PeerConfigState,
    availableIfaces: List<String>,
    onDismiss: () -> Unit,
    onSave: (PeerConfigState) -> Unit
) {
    var peerId by remember { mutableStateOf(initial.id) }
    var callsign by remember { mutableStateOf(initial.callsign) }
    var desc by remember { mutableStateOf(initial.description) }
    var ifaceId by remember { mutableStateOf(initial.ifaceId.ifBlank { availableIfaces.firstOrNull() ?: "axudp0" }) }
    var host by remember { mutableStateOf(initial.host) }
    var port by remember { mutableStateOf(initial.port.toString()) }
    var allowInbound by remember { mutableStateOf(initial.allowInbound) }
    var allowOutbound by remember { mutableStateOf(initial.allowOutbound) }
    val validHost = PeerValidator.isValidHostOrDmrId(host)

    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(
            modifier = Modifier
                .padding(18.dp)
                .verticalScroll(rememberScrollState())
        ) {
            Text("Edit Peer", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(8.dp))
            OutlinedTextField(value = peerId, onValueChange = { peerId = it }, label = { Text("Peer Instance ID") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(6.dp))
            OutlinedTextField(value = callsign, onValueChange = { callsign = it.uppercase() }, label = { Text("Callsign") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(6.dp))
            OutlinedTextField(value = desc, onValueChange = { desc = it }, label = { Text("Description") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(6.dp))
            OutlinedTextField(value = ifaceId, onValueChange = { ifaceId = it }, label = { Text("Interface") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(6.dp))
            OutlinedTextField(
                value = host,
                onValueChange = { host = it },
                isError = !validHost,
                label = { Text("Host / IPv4 / 24-bit DMR ID") },
                modifier = Modifier.fillMaxWidth()
            )
            Spacer(Modifier.height(6.dp))
            OutlinedTextField(value = port, onValueChange = { port = it }, label = { Text("Port") }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(6.dp))
            Row(verticalAlignment = Alignment.CenterVertically) {
                Checkbox(checked = allowInbound, onCheckedChange = { allowInbound = it })
                Text("Allow Inbound")
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Checkbox(checked = allowOutbound, onCheckedChange = { allowOutbound = it })
                Text("Allow Outbound")
            }
            Spacer(Modifier.height(10.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                TextButton(onClick = onDismiss) { Text("Cancel") }
                Spacer(Modifier.width(8.dp))
                Button(
                    enabled = validHost && callsign.isNotBlank(),
                    onClick = {
                        onSave(
                            initial.copy(
                                id = peerId.ifBlank { callsign.lowercase() },
                                callsign = callsign,
                                description = desc,
                                ifaceId = ifaceId,
                                host = host.trim(),
                                port = port.toIntOrNull() ?: 10093,
                                allowInbound = allowInbound,
                                allowOutbound = allowOutbound,
                                autoLearned = false
                            )
                        )
                    }
                ) { Text("Save Peer") }
            }
        }
    }
}

@Composable
fun EditPeerDialog(
    initial: PeerConfigState,
    availableIfaces: List<String>,
    onDismiss: () -> Unit,
    onSave: (PeerConfigState) -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        EditPeerCard(initial, availableIfaces, onDismiss, onSave)
    }
}

@Composable
fun BansCard(
    bans: List<BanEntryState>,
    onDismiss: () -> Unit,
    onOpenKick: () -> Unit,
    onOpenBan: () -> Unit,
    onUnban: (String) -> Unit
) {
    var selectedCall by remember { mutableStateOf(bans.firstOrNull()?.callsign) }
    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.padding(18.dp)) {
            Text("Existing Bans", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(8.dp))
            if (bans.isEmpty()) {
                Text("No active bans.", style = MaterialTheme.typography.bodyMedium)
            } else {
                LazyColumn(modifier = Modifier.heightIn(max = 200.dp)) {
                    items(bans) { b ->
                        val sel = b.callsign == selectedCall
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .background(
                                    if (sel) MaterialTheme.colorScheme.primaryContainer
                                    else Color.Transparent
                                )
                                .clickable { selectedCall = b.callsign }
                                .padding(horizontal = 6.dp, vertical = 5.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Column(modifier = Modifier.weight(1f)) {
                                Text(
                                    "${b.callsign} | ${b.liftAt}",
                                    fontWeight = FontWeight.SemiBold,
                                    style = MaterialTheme.typography.bodyMedium
                                )
                                Text(b.reason, style = MaterialTheme.typography.bodySmall)
                            }
                            Text(b.bannedAt, style = MaterialTheme.typography.labelSmall)
                        }
                    }
                }
            }
            Spacer(Modifier.height(12.dp))
            Row(
                modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                OutlinedButton(
                    enabled = selectedCall != null,
                    onClick = { selectedCall?.let(onUnban) }
                ) { Text("Unban") }
                OutlinedButton(onClick = onOpenKick) { Text("Kick...") }
                OutlinedButton(onClick = onOpenBan) { Text("Ban...") }
                Spacer(Modifier.weight(1f))
                Button(onClick = onDismiss) { Text("Close") }
            }
        }
    }
}

@Composable
fun BansDialog(
    bans: List<BanEntryState>,
    onDismiss: () -> Unit,
    onOpenKick: () -> Unit,
    onOpenBan: () -> Unit,
    onUnban: (String) -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        BansCard(bans, onDismiss, onOpenKick, onOpenBan, onUnban)
    }
}

@Composable
fun KickBanCard(
    isBan: Boolean,
    sessions: List<SessionState>,
    onDismiss: () -> Unit,
    onConfirmKick: (callsign: String, reason: String) -> Unit,
    onConfirmBan: (callsign: String, banEntry: BanEntryState) -> Unit
) {
    val inboundUsers = remember(sessions) { OykKickBanLogic.filterInboundUsers(sessions) }
    var picker by remember(inboundUsers) {
        mutableStateOf(
            if (inboundUsers.isNotEmpty()) {
                val base = OykKickBanLogic.baseCallsign(inboundUsers.first().callsign)
                OykKickBanLogic.PickerState(base, base.length, base.length, 0, false)
            } else {
                OykKickBanLogic.PickerState()
            }
        )
    }
    var reason by remember(isBan) {
        mutableStateOf(if (isBan) "BANNED BY OPERATOR" else "KICKED BY OPERATOR")
    }
    var hardBan by remember { mutableStateOf(false) }
    var duration by remember { mutableStateOf("permanent") }

    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(
            modifier = Modifier
                .padding(18.dp)
                .verticalScroll(rememberScrollState())
        ) {
            Text(
                if (isBan) "Ban User" else "Kick User",
                style = MaterialTheme.typography.titleLarge
            )
            Spacer(Modifier.height(8.dp))
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(MaterialTheme.colorScheme.surfaceVariant)
                    .padding(horizontal = 8.dp, vertical = 4.dp),
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text("Callsign", fontWeight = FontWeight.Bold, style = MaterialTheme.typography.labelSmall)
                Text("Since", fontWeight = FontWeight.Bold, style = MaterialTheme.typography.labelSmall)
            }
            if (inboundUsers.isEmpty()) {
                Text("No active inbound connections.", style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(6.dp))
            } else {
                Column(modifier = Modifier.fillMaxWidth().heightIn(max = 140.dp)) {
                    inboundUsers.forEachIndexed { idx, s ->
                        val sel = idx == picker.selectedIdx
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .background(
                                    if (sel) MaterialTheme.colorScheme.primaryContainer
                                    else Color.Transparent
                                )
                                .clickable {
                                    val base = OykKickBanLogic.baseCallsign(s.callsign)
                                    picker = OykKickBanLogic.PickerState(base, base.length, base.length, idx, false)
                                }
                                .padding(horizontal = 8.dp, vertical = 5.dp),
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Text(s.callsign, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodyMedium)
                            Text(s.sinceHms, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall)
                        }
                    }
                }
            }
            Spacer(Modifier.height(6.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                OutlinedTextField(
                    value = TextFieldValue(picker.input, TextRange(picker.selStart, picker.selEnd)),
                    onValueChange = { tfv ->
                        picker = OykKickBanLogic.onTyping(picker, tfv.text, tfv.selection.start, inboundUsers)
                    },
                    label = { Text("Callsign") },
                    singleLine = true,
                    modifier = Modifier.weight(1f).testTag("kick_ban_callsign_input")
                )
                OutlinedButton(
                    onClick = { picker = OykKickBanLogic.onArrow(picker, -1, inboundUsers) },
                    modifier = Modifier.testTag("kick_ban_prev")
                ) { Text("\u2191") }
                OutlinedButton(
                    onClick = { picker = OykKickBanLogic.onArrow(picker, 1, inboundUsers) },
                    modifier = Modifier.testTag("kick_ban_next")
                ) { Text("\u2193") }
            }
            Spacer(Modifier.height(6.dp))
            OutlinedTextField(
                value = reason,
                onValueChange = { reason = it },
                label = { Text("Reason") },
                singleLine = true,
                modifier = Modifier.fillMaxWidth()
            )
            if (isBan) {
                Spacer(Modifier.height(6.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(checked = hardBan, onCheckedChange = { hardBan = it })
                        Text("Hard Ban", style = MaterialTheme.typography.bodySmall)
                    }
                    OutlinedTextField(
                        value = duration,
                        onValueChange = { duration = it },
                        label = { Text("Duration") },
                        singleLine = true,
                        modifier = Modifier.weight(1f)
                    )
                }
            }
            Spacer(Modifier.height(12.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                TextButton(onClick = onDismiss) { Text("Cancel") }
                Spacer(Modifier.width(8.dp))
                Button(
                    enabled = picker.input.isNotBlank(),
                    onClick = {
                        val target = OykKickBanLogic.baseCallsign(picker.input)
                        val msg = reason.ifBlank { if (isBan) "BANNED BY OPERATOR" else "KICKED BY OPERATOR" }
                        if (isBan) {
                            onConfirmBan(target, BanEntryState(target, hardBan = hardBan, appealAllowed = false, liftAt = duration.ifBlank { "permanent" }, reason = msg))
                        } else {
                            onConfirmKick(target, msg)
                        }
                    },
                    colors = ButtonDefaults.buttonColors(containerColor = MaterialTheme.colorScheme.error)
                ) { Text(if (isBan) "Ban" else "Kick") }
            }
        }
    }
}

@Composable
fun KickBanDialog(
    isBan: Boolean,
    sessions: List<SessionState>,
    onDismiss: () -> Unit,
    onConfirmKick: (callsign: String, reason: String) -> Unit,
    onConfirmBan: (callsign: String, banEntry: BanEntryState) -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        KickBanCard(isBan, sessions, onDismiss, onConfirmKick, onConfirmBan)
    }
}

@Composable
fun YappUploadCard(
    candidates: List<String> = listOf("files/bulletins/welcome.txt", "files/readme.txt", "incoming/fieldday.txt"),
    onDismiss: () -> Unit,
    onSend: (String) -> Unit
) {
    var selected by remember { mutableStateOf(candidates.firstOrNull() ?: "files/bulletins/welcome.txt") }
    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.padding(18.dp)) {
            Text("YAPP Upload", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(8.dp))
            Text("Select file to upload via YAPP:", style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.height(6.dp))
            candidates.forEach { rel ->
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(if (selected == rel) MaterialTheme.colorScheme.primaryContainer else Color.Transparent)
                        .clickable { selected = rel }
                        .padding(horizontal = 8.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    RadioButton(selected = selected == rel, onClick = { selected = rel })
                    Text(rel, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall)
                }
            }
            Spacer(Modifier.height(10.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                TextButton(onClick = onDismiss) { Text("Cancel") }
                Spacer(Modifier.width(8.dp))
                Button(onClick = { onSend(selected) }) { Text("Send") }
            }
        }
    }
}

@Composable
fun YappUploadDialog(
    onDismiss: () -> Unit,
    onSend: (String) -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        YappUploadCard(onDismiss = onDismiss, onSend = onSend)
    }
}

@Composable
fun YappDownloadCard(
    fileName: String,
    destRelPath: String,
    receivedBytes: Long,
    totalBytes: Long,
    onDismiss: () -> Unit
) {
    val pct = if (totalBytes > 0L) ((receivedBytes * 100L) / totalBytes).toInt().coerceIn(0, 100) else 0
    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.padding(18.dp)) {
            Text("YAPP Download", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(10.dp))
            Text("Receiving: $fileName -> $destRelPath", fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(10.dp))
            LinearProgressIndicator(progress = { pct / 100f }, modifier = Modifier.fillMaxWidth())
            Spacer(Modifier.height(6.dp))
            Text("Progress: $pct% ($receivedBytes / $totalBytes bytes)", style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.height(12.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                Button(onClick = onDismiss) { Text("Cancel") }
            }
        }
    }
}

@Composable
fun YappDownloadDialog(
    fileName: String,
    destRelPath: String,
    receivedBytes: Long,
    totalBytes: Long,
    onDismiss: () -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        YappDownloadCard(fileName, destRelPath, receivedBytes, totalBytes, onDismiss)
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ThemeSettingsCard(
    cfg: NodeConfigState,
    systemDark: Boolean,
    onDismiss: () -> Unit,
    onSave: (selectedTheme: String, updatedCustomThemes: List<ThemeConfigState>) -> Unit,
    onPreview: (selectedTheme: String, updatedCustomThemes: List<ThemeConfigState>) -> Unit = { _, _ -> }
) {
    var selectedName by remember { mutableStateOf(cfg.themeName.ifBlank { "native" }) }
    var customs by remember { mutableStateOf(cfg.customThemes) }
    var menuExpanded by remember { mutableStateOf(false) }
    val allNames = remember(customs) {
        listOf("native", "dark", "light") + customs.map { it.name }
    }
    var selectedRole by remember { mutableStateOf(ThemeRole.BG) }
    LaunchedEffect(selectedName, customs) {
        onPreview(selectedName, customs)
    }
    val activePalette = remember(selectedName, customs, systemDark) {
        when (selectedName.lowercase()) {
            "native" -> BuiltinThemes.builtinPalette("native", systemDark)
            "dark" -> BuiltinThemes.builtinPalette("dark", true)
            "light" -> BuiltinThemes.builtinPalette("light", false)
            else -> customs.firstOrNull { it.name.equals(selectedName, true) }
                ?: BuiltinThemes.builtinPalette("native", systemDark)
        }
    }
    var hexInput by remember(selectedName, selectedRole) {
        mutableStateOf(activePalette.colors[selectedRole] ?: "#10141A")
    }

    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.padding(18.dp)) {
            Text("Theme", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(8.dp))
            ExposedDropdownMenuBox(
                expanded = menuExpanded,
                onExpandedChange = { menuExpanded = !menuExpanded }
            ) {
                OutlinedTextField(
                    value = selectedName,
                    onValueChange = {},
                    readOnly = true,
                    label = { Text("Theme") },
                    trailingIcon = { ExposedDropdownMenuDefaults.TrailingIcon(expanded = menuExpanded) },
                    modifier = Modifier
                        .fillMaxWidth()
                        .menuAnchor(MenuAnchorType.PrimaryNotEditable)
                        .testTag("theme_selector_dropdown")
                )
                ExposedDropdownMenu(
                    expanded = menuExpanded,
                    onDismissRequest = { menuExpanded = false }
                ) {
                    allNames.forEach { nm ->
                        DropdownMenuItem(
                            text = { Text(nm) },
                            onClick = {
                                selectedName = nm
                                menuExpanded = false
                            }
                        )
                    }
                }
            }
            Spacer(Modifier.height(8.dp))
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(MaterialTheme.colorScheme.surfaceVariant)
                    .padding(horizontal = 6.dp, vertical = 4.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("Role", fontWeight = FontWeight.Bold, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
                Text("Color", fontWeight = FontWeight.Bold, style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(78.dp))
                Text("Preview", fontWeight = FontWeight.Bold, style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(56.dp))
            }
            Column(modifier = Modifier.fillMaxWidth()) {
                ThemeRole.entries.forEach { role ->
                    val colHex = activePalette.colors[role] ?: "#10141A"
                    val swatch = parseComposeColor(colHex, Color.Black)
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable {
                                selectedRole = role
                                hexInput = colHex
                            }
                            .padding(horizontal = 6.dp, vertical = 4.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            role.label,
                            fontWeight = if (selectedRole == role) FontWeight.Bold else FontWeight.Normal,
                            modifier = Modifier.weight(1f)
                        )
                        Text(colHex, fontFamily = FontFamily.Monospace, modifier = Modifier.width(78.dp))
                        Box(
                            modifier = Modifier
                                .width(56.dp)
                                .height(18.dp)
                                .background(swatch, RoundedCornerShape(4.dp))
                                .border(1.dp, MaterialTheme.colorScheme.outline, RoundedCornerShape(4.dp))
                        )
                    }
                }
            }
            Spacer(Modifier.height(8.dp))
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                OutlinedTextField(
                    value = hexInput,
                    onValueChange = { hexInput = it },
                    label = { Text("Color #RRGGBB (${selectedRole.label})") },
                    singleLine = true,
                    modifier = Modifier.weight(1f)
                )
                Button(
                    enabled = BuiltinThemes.isValidHexColor(hexInput),
                    onClick = {
                        val norm = BuiltinThemes.normalizeHexColor(hexInput)
                        if (BuiltinThemes.isBuiltin(selectedName)) {
                            val cloneDark = if (selectedName.equals("light", true)) false else activePalette.isDarkBase
                            val cloneName = BuiltinThemes.makeCustomCloneName(customs, cloneDark)
                            val newMap = activePalette.colors.toMutableMap().apply { put(selectedRole, norm) }
                            customs = customs + ThemeConfigState(cloneName, cloneDark, newMap)
                            selectedName = cloneName
                        } else {
                            customs = customs.map { th ->
                                if (th.name.equals(selectedName, true)) {
                                    th.copy(colors = th.colors.toMutableMap().apply { put(selectedRole, norm) })
                                } else th
                            }
                        }
                    }
                ) { Text("Apply Color") }
            }
            Spacer(Modifier.height(12.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                TextButton(onClick = onDismiss) { Text("Cancel") }
                Spacer(Modifier.width(8.dp))
                Button(onClick = { onSave(selectedName, customs) }) { Text("Save & Apply") }
            }
        }
    }
}

@Composable
fun ThemeSettingsDialog(
    cfg: NodeConfigState,
    systemDark: Boolean,
    onDismiss: () -> Unit,
    onSave: (selectedTheme: String, updatedCustomThemes: List<ThemeConfigState>) -> Unit,
    onPreview: (selectedTheme: String, updatedCustomThemes: List<ThemeConfigState>) -> Unit = { _, _ -> }
) {
    Dialog(onDismissRequest = onDismiss) {
        ThemeSettingsCard(cfg, systemDark, onDismiss, onSave, onPreview)
    }
}

@Composable
fun ExitCard(
    autoLearnedCount: Int,
    onDismiss: () -> Unit,
    onSaveAndExit: () -> Unit,
    onDiscardAndExit: () -> Unit,
    onReviewPeers: () -> Unit
) {
    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.padding(20.dp)) {
            Text(
                if (autoLearnedCount > 0) "Auto-Learned Peers ($autoLearnedCount)" else "Exit OYK NODE",
                style = MaterialTheme.typography.titleLarge
            )
            Spacer(Modifier.height(10.dp))
            Text(
                if (autoLearnedCount > 0) {
                    "$autoLearnedCount auto-learned peer(s) were added during this session. " +
                        "Save them to your peers configuration, discard them, or review in Peers?"
                } else {
                    "Shut down OYK NODE and disconnect all active sessions?"
                },
                style = MaterialTheme.typography.bodyMedium
            )
            Spacer(Modifier.height(14.dp))
            if (autoLearnedCount > 0) {
                Column(modifier = Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(
                        onClick = onSaveAndExit,
                        modifier = Modifier.fillMaxWidth()
                    ) { Text("Save & Exit", maxLines = 1, softWrap = false) }
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        OutlinedButton(onClick = onReviewPeers) { Text("Review", maxLines = 1, softWrap = false) }
                        TextButton(onClick = onDiscardAndExit) { Text("Discard", maxLines = 1, softWrap = false) }
                        TextButton(onClick = onDismiss) { Text("Cancel", maxLines = 1, softWrap = false) }
                    }
                }
            } else {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                    TextButton(onClick = onDismiss) { Text("Cancel") }
                    Spacer(Modifier.width(8.dp))
                    Button(onClick = onDiscardAndExit) { Text("Shutdown") }
                }
            }
        }
    }
}

@Composable
fun ExitDialog(
    autoLearnedCount: Int,
    onDismiss: () -> Unit,
    onSaveAndExit: () -> Unit,
    onDiscardAndExit: () -> Unit,
    onReviewPeers: () -> Unit
) {
    Dialog(onDismissRequest = onDismiss) {
        ExitCard(autoLearnedCount, onDismiss, onSaveAndExit, onDiscardAndExit, onReviewPeers)
    }
}

@Composable
fun TerminalHelpCard(onDismiss: () -> Unit) {
    val entries = listOf(
        Triple("Ctrl-A Z", "Show hotkey help", "F1"),
        Triple("Ctrl-A C", "Connect target / port", "F2"),
        Triple("Ctrl-A L", "Connect local node", "-"),
        Triple("Ctrl-A B", "Connect local BBS", "-"),
        Triple("Ctrl-A T", "Connect local CHAT", "-"),
        Triple("Ctrl-A D", "Disconnect active session", "F4"),
        Triple("Ctrl-A S", "Send file over YAPP", "F3"),
        Triple("Ctrl-A K", "Abort YAPP transfer", "F6"),
        Triple("Ctrl-A E", "Cycle EOL (CR / LF / CRLF)", "-"),
        Triple("Ctrl-A P", "List configured ports", "-"),
        Triple("Ctrl-A W", "Clear terminal output", "-"),
        Triple("Ctrl-A X", "Return to console", "Esc")
    )
    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp)) {
            Text("Terminal Hotkey Help", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(4.dp))
            Text(
                "Command prefix: Ctrl-A (press Ctrl-A, then hotkey)",
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.primary
            )
            Spacer(Modifier.height(8.dp))
            HorizontalDivider()
            Spacer(Modifier.height(6.dp))
            entries.forEach { (k, act, alt) ->
                Row(
                    modifier = Modifier.fillMaxWidth().padding(vertical = 2.dp),
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text(k, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(84.dp))
                    Text(act, style = MaterialTheme.typography.bodySmall, modifier = Modifier.weight(1f))
                    Text(alt, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.labelSmall)
                }
            }
            Spacer(Modifier.height(10.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                Button(onClick = onDismiss) { Text("Close") }
            }
        }
    }
}

@Composable
fun FilePaneBox(
    title: String,
    entries: List<OykBbsDirEntryState>,
    selectedIdx: Int,
    active: Boolean,
    onSelect: (Int) -> Unit,
    onOpenDir: (String) -> Unit,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier
            .border(
                width = if (active) 2.dp else 1.dp,
                color = if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outline,
                shape = RoundedCornerShape(8.dp)
            )
            .padding(8.dp)
    ) {
        Text(
            title,
            style = MaterialTheme.typography.titleSmall,
            color = if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface
        )
        Spacer(Modifier.height(4.dp))
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(MaterialTheme.colorScheme.surfaceVariant)
                .padding(horizontal = 6.dp, vertical = 3.dp),
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text("Name", style = MaterialTheme.typography.labelSmall, fontWeight = FontWeight.Bold)
            Text("Size", style = MaterialTheme.typography.labelSmall, fontWeight = FontWeight.Bold)
        }
        Spacer(Modifier.height(2.dp))
        Column(modifier = Modifier.weight(1f, fill = true).fillMaxWidth().verticalScroll(rememberScrollState())) {
            if (entries.isEmpty()) {
                Text("(empty)", style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(6.dp))
            } else {
                entries.forEachIndexed { idx, e ->
                    val isSel = active && idx == selectedIdx
                    val sz = when {
                        e.isParent -> "<UP>"
                        e.isDir -> "<DIR>"
                        else -> "${e.sizeBytes} B"
                    }
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .background(if (isSel) MaterialTheme.colorScheme.primaryContainer else Color.Transparent)
                            .clickable {
                                onSelect(idx)
                                if (e.isDir || e.isParent) onOpenDir(e.name)
                            }
                            .padding(horizontal = 6.dp, vertical = 3.dp),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(e.name, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall)
                        Text(sz, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
        }
    }
}

@Composable
fun NodeMenuDrawerContent(
    acceptIncoming: Boolean,
    onAction: (String) -> Unit
) {
    val entries = listOf(
        "Allow Incoming Connections",
        "Deny Incoming Connections",
        "Local Terminal...",
        "Manage Files Area...",
        "Radio Control...",
        "Settings...",
        "Kick / Ban Users...",
        "Terminal Hotkey Help...",
        "About OYK NODE...",
        "Exit"
    )
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(14.dp)
    ) {
        Text(
            "Node Menu (${if (acceptIncoming) "IN: ALLOW" else "IN: DENY"})",
            style = MaterialTheme.typography.titleMedium,
            color = MaterialTheme.colorScheme.primary
        )
        Spacer(Modifier.height(8.dp))
        entries.forEachIndexed { idx, label ->
            if (idx == 2 || idx == 7 || idx == 9) {
                HorizontalDivider(modifier = Modifier.padding(vertical = 4.dp))
            }
            TextButton(
                onClick = { onAction(label) },
                modifier = Modifier.fillMaxWidth()
            ) {
                Text(label, modifier = Modifier.fillMaxWidth())
            }
        }
    }
}

@Suppress("UNUSED_PARAMETER")
@Composable
fun AboutCard(
    callsign: String,
    alias: String,
    onDismiss: () -> Unit
) {
    Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 6.dp) {
        Column(modifier = Modifier.fillMaxWidth().padding(18.dp)) {
            Text("About OYK NODE", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.Top
            ) {
                Image(
                    painter = painterResource(id = R.drawable.ic_oyk_logo),
                    contentDescription = "OYK NODE Logo",
                    modifier = Modifier.size(64.dp)
                )
                val aboutScroll = rememberScrollState()
                Column(modifier = Modifier.weight(1f)) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .heightIn(max = 200.dp)
                    ) {
                        Column(
                            modifier = Modifier
                                .weight(1f)
                                .verticalScroll(aboutScroll)
                                .padding(end = 6.dp)
                        ) {
                            Text(
                                "OYK NODE, An Amateur Radio Packet Node by KR4OYK\n" +
                                    "Implemented in modular Kotlin & C++20.\n\n" +
                                    "Modules: Node, BBS, CHAT, Terminal\n" +
                                    "Radio Protocols: AX.25, KISS, AXUDP, AXIP, Telnet\n" +
                                    "Data Protocols: YAPP\n" +
                                    "Gateway Protocols: PPP, USB-NCM\n\n" +
                                    "Copyright (C) 2026 KR4OYK - David Kuder\n" +
                                    "Licensed for redistribution under GPL-3.0 or later.\n\n" +
                                    "Contains portions under copyright from AndroidX / Jetpack Compose contributors (Apache-2.0).",
                                style = MaterialTheme.typography.bodySmall
                            )
                        }
                        if (aboutScroll.maxValue > 0) {
                            val ratio = if (aboutScroll.maxValue > 0) {
                                aboutScroll.value.toFloat() / aboutScroll.maxValue.toFloat()
                            } else 0f
                            Box(
                                modifier = Modifier
                                    .width(4.dp)
                                    .fillMaxHeight()
                                    .background(MaterialTheme.colorScheme.surfaceVariant, RoundedCornerShape(2.dp))
                            ) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .height(32.dp)
                                        .offset(y = (120 * ratio).dp)
                                        .background(MaterialTheme.colorScheme.primary, RoundedCornerShape(2.dp))
                                )
                            }
                        }
                    }
                }
            }
            Spacer(Modifier.height(14.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                Button(onClick = onDismiss) { Text("OK") }
            }
        }
    }
}
